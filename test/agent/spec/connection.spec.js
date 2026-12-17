'use strict'

/* global describe, context, before, beforeEach, after, afterEach, it */
const assert = require('assert').strict
const {
  Agent,
  Broker,
  Connection,
  FakeBroker,
  until,
  wait
} = require('../harness')

describe('The connection of an agent', () => {
  it('waits for a broker that is not there yet', async () => {
    const broker = await Broker.create()
    const agent = new Agent(broker)
    await until(() => /error/.test(agent.log), 'the first trial to fail')
    await broker.start()
    const connection = await Connection.open(broker)
    await connection.ready(agent)
    assert.equal(await connection.call(agent, 'Counter/next', [1]), 2)
    await connection.end()
    await agent.kill()
    await broker.end()
  })

  context('after the broker was gone', () => {
    let id
    let topic
    let broker
    let connection
    let agent
    before(async () => {
      broker = await Broker.start()
      const earlier = await Connection.open(broker)
      const listening = await Connection.open(broker)
      agent = new Agent(broker)
      await earlier.ready(agent)
      await earlier.call(agent, 'Counter/__createShared__', ['shared', 5])
      await earlier.call(agent, 'Counter/__createIsolated__', ['isolated', 6])
      id = earlier.id
      topic = `${listening.id}/s1`
      await listening.call(agent, 'Counter/shared/onValue', [`__e__${topic}`])
      await broker.kill()
      await broker.start()
      connection = await Connection.open(broker)
      await connection.ready(agent)
    })
    after(async () => {
      await connection.end()
      await agent.kill()
      await broker.end()
    })

    it('is there again, with everything announced', async () => {
      assert.equal(await connection.call(agent, 'Counter/next', [1]), 2)
      const { instances } = await connection.classInfo(agent, 'Counter')
      assert.deepEqual(instances, ['shared'])
      await connection.classInfo(agent, 'Counter', undefined, false)
    })

    it('reaches the instances from before', async () => {
      assert.equal(await connection.call(agent, 'Counter/shared/value'), 5)
      const owner = await Connection.open(broker, { id })
      assert.equal(await owner.call(agent, 'Counter/isolated/value'), 6)
      // and still knows whose they are
      const alive = await connection.call(agent, 'Counter/alive')
      await owner.end()
      await until(
        async () =>
          (await connection.call(agent, 'Counter/alive')) === alive - 1,
        'the isolated one to go'
      )
    })

    it('delivers the events somebody listened to before', async () => {
      await connection.subscribe(topic)
      await connection.call(agent, 'Counter/shared/increment')
      const [event] = await until(() => {
        const events = connection.on(topic)
        return events.length && events
      }, 'the event')
      assert.deepEqual(event.json.a, [6])
    })
  })

  it('is given up when the broker falls silent', async () => {
    // Nothing closes a connection whose other end is gone without a word
    const servesThenFallsSilent = async () => {
      const broker = await FakeBroker.start()
      const agent = new Agent(broker)
      await until(() => broker.on(`${agent.topic}/__agentInfo__`).length, 'it')
      broker.isMute = true
      await until(() => broker.connections.length > 1, 'another trial', 40000)
      const silence = broker.connections[1].at - broker.connections[0].at
      // the broker has the time to answer two pings
      assert.ok(silence > 20000, `gave up after ${silence} ms`)
      broker.isMute = false
      broker.drop()
      await until(
        () => broker.on(`${agent.topic}/__agentInfo__`).length > 1,
        'the agent to be back'
      )
      return [broker, agent]
    }
    const neverSaysAWord = async options => {
      const broker = await FakeBroker.start({ isMute: true })
      const agent = new Agent(broker, [], options)
      await until(() => broker.connections.length > 1, 'another trial', 20000)
      return [broker, agent]
    }
    const ended = await Promise.all([
      servesThenFallsSilent(),
      neverSaysAWord(),
      neverSaysAWord({ tlsScheme: 'mqtts' })
    ])
    for (const [broker, agent] of ended) {
      await agent.kill()
      await broker.end()
    }
  }).timeout(60000)

  for (const isTls of [false, true]) {
    const how = isTls ? 'with TLS' : 'without TLS'
    it(`is not disturbed by what happens meanwhile, ${how}`, async () => {
      const broker = await FakeBroker.start({ isTls })
      const agent = new Agent(broker, [], isTls ? { tlsScheme: 'ssl' } : {})
      const info = `${agent.topic}/__agentInfo__`
      await until(() => broker.on(info).length, 'the agent')
      const client = 'test/somebody/secret'
      const request = (target, a) =>
        broker.deliver(`${agent.topic}/Counter/${target}`, {
          a,
          i: target,
          s: client
        })
      request('__static__/__createShared__', ['c'])
      // It tries again after three seconds, and is served one second later
      for (let ms = 3000; ms < 4000; ms += 50) {
        request('c/later', [`__f__${ms}`, ms])
      }
      request('c/value', [])
      await until(
        () => broker.on(client).some(({ json }) => json.i === 'c/value'),
        'the calls to be made'
      )
      broker.hesitation = 1000
      broker.drop()
      await until(() => broker.on(info).length === 2, 'it to be back')
      assert.equal(broker.connections.length, 2)
      const [connect, ...others] = broker.all().filter(
        ({ connection }) => connection === 2
      )
      assert.equal(connect.cmd, 'connect')
      const first = others.findIndex(({ cmd }) => cmd === 'publish')
      assert.equal(others[first].topic, info)
      await agent.kill()
      await broker.end()
    })
  }

  it('lasts when there is nothing to say', async () => {
    const broker = await FakeBroker.start()
    const agent = new Agent(broker)
    await until(() => broker.all('pingreq').length > 2, 'pings', 40000)
    assert.equal(broker.connections.length, 1)
    await agent.kill()
    await broker.end()
  }).timeout(60000)

  context('when the broker refuses a subscription (TR-7)', () => {
    let broker
    let agent
    let topic
    beforeEach(async () => {
      broker = await FakeBroker.start()
    })
    afterEach(async () => {
      await agent.kill()
      await broker.end()
    })

    const serve = async refuses => {
      broker.refuses = refuses
      agent = new Agent(broker)
      topic = `${agent.topic}/Counter/__static__/next`
      await until(
        () => broker.on(`${agent.topic}/Tools/__classInfo__`).length,
        'the announcement'
      )
    }
    const request = (path, a, s = 'test/somebody/secret') => {
      broker.deliver(`${agent.topic}/${path}`, { a, i: path, s })
    }

    it('announces itself and tries again, less and less often', async () => {
      await serve(topic => topic.endsWith('/next'))
      await until(() => broker.subscriptions(topic).length === 4, 'trials')
      broker.refuses = () => false
      const at = broker.subscriptions(topic).map(packet => packet.at)
      const pauses = at.slice(1).map((time, n) => time - at[n])
      for (const [n, expected] of [1000, 2000, 4000].entries()) {
        assert.ok(Math.abs(pauses[n] - expected) < 500, `paused ${pauses}`)
      }
      // what was granted is left alone
      const others = `${agent.topic}/Counter/__static__/alive`
      assert.equal(broker.subscriptions(others).length, 1)
    })

    it('says so once, and once when it is granted', async () => {
      await serve(topic => topic.endsWith('/next'))
      await until(() => broker.subscriptions(topic).length === 2, 'a trial')
      broker.refuses = () => false
      await until(() => agent.log.includes(`may subscribe ${topic}`), 'the log')
      const count = text => agent.log.split(text).length - 1
      assert.equal(count(`refused to let the agent subscribe ${topic}`), 1)
      assert.equal(count('refused to let'), 1)
      await wait(4500)
      assert.equal(broker.subscriptions(topic).length, 3)
      assert.equal(count('may subscribe'), 1)
      // and begins anew with a short pause
      broker.refuses = topic => topic.endsWith('/late/+')
      request('Counter/__static__/__createShared__', ['late'])
      const late = `${agent.topic}/Counter/late/+`
      await until(() => broker.subscriptions(late).length === 2, 'a trial', 1500)
    })

    it('forgets what it does not need any more', async () => {
      await serve(topic => /late|__clientInfo__/.test(topic))
      const late = `${agent.topic}/Counter/late/+`
      const presence = 'test/somebody/secret/__clientInfo__'
      request('Counter/__static__/__createIsolated__', ['late'])
      await until(() => broker.subscriptions(late).length, 'the instance')
      request('Counter/__static__/__delete__', ['late'])
      await until(() => broker.all('unsubscribe').length === 2, 'its end')
      await wait(1500)
      assert.equal(broker.subscriptions(late).length, 1)
      assert.equal(broker.subscriptions(presence).length, 1)
      // nor when the refusal comes after that
      broker.isPatient = true
      request('Counter/__static__/__createShared__', ['late'])
      await until(() => broker.subscriptions(late).length === 2, 'it')
      request('Counter/__static__/__delete__', ['late'])
      await until(() => broker.all('unsubscribe').length === 3, 'its end')
      broker.grant(broker.subscriptions(late)[1].messageId)
      await wait(1500)
      assert.equal(broker.subscriptions(late).length, 2)
    })

    it('leaves it to the next connection once this one is lost', async () => {
      await serve(topic => topic.endsWith('/next'))
      await until(() => broker.subscriptions(topic).length === 2, 'a trial')
      broker.drop()
      await until(() => broker.connections.length === 2, 'the next one')
      await until(() => broker.subscriptions(topic).length === 4, 'trials')
      const [, , first, second] = broker.subscriptions(topic)
      assert.equal(first.connection, 2)
      assert.ok(Math.abs(second.at - first.at - 1000) < 500)
    })
  })

  context('with a login', () => {
    let broker
    let connection
    before(async () => {
      broker = await Broker.start({ users: { agent: 'right', test: 'test' } })
      connection = await Connection.open(broker, {
        username: 'test',
        password: 'test'
      })
    })
    after(async () => {
      await connection.end()
      await broker.end()
    })

    it('is established with the right password', async () => {
      const agent = new Agent(broker, ['-u', 'agent', '-p', 'right'])
      await connection.ready(agent)
      assert.equal(await connection.call(agent, 'Counter/next', [1]), 2)
      assert.ok(!agent.log.includes('right'), 'the password is in the log')
      await agent.kill()
    })

    it('is refused with a wrong one, and tried again', async () => {
      const agent = new Agent(broker, ['-u', 'agent', '-p', 'wrong'])
      await until(
        () => (agent.log.match(/try connect again/g) || []).length === 2,
        'a second trial'
      )
      assert.ok(agent.isRunning)
      assert.ok(!agent.log.includes('[OK]'))
      await agent.kill()
    })
  })

  context('with --bestEffort and --no-bestEffort', () => {
    let broker
    before(async () => {
      broker = await Broker.start()
    })
    after(() => broker.end())

    for (const [args, qos] of [
      [[], 0],
      [['--bestEffort'], 0],
      [['--no-bestEffort'], 1]
    ]) {
      it(`delivers with QoS ${qos}: ${args[0] || 'the default'}`, async () => {
        const connection = await Connection.open(broker)
        await connection.subscribe(connection.id, 1)
        const agent = new Agent(broker, args)
        const topic = `${agent.topic}/Counter/__classInfoConcise__`
        await connection.subscribe(topic, 1)
        await connection.ready(agent)
        await connection.call(agent, 'Counter/next', [1])
        const [answer] = connection.on(connection.id)
        assert.equal(answer.qos, qos)
        await connection.classInfo(agent, 'Counter')
        assert.equal(connection.on(topic)[0].qos, qos)
        await connection.end()
        await agent.kill()
      })
    }
  })

  context('with TLS', () => {
    let broker
    let connection
    before(async () => {
      broker = await Broker.start({ tls: 'DNS:localhost,IP:127.0.0.1' })
      connection = await Connection.open(broker)
    })
    after(async () => {
      await connection.end()
      await broker.end()
    })

    for (const tlsScheme of ['ssl', 'mqtts']) {
      it(`is established to ${tlsScheme}://`, async () => {
        const agent = new Agent(broker, [], { tlsScheme })
        await connection.ready(agent)
        await connection.call(agent, 'Counter/__createShared__', [tlsScheme])
        const value = await connection.call(
          agent,
          `Counter/${tlsScheme}/increment`
        )
        assert.equal(value, 1)
        const text = 'x'.repeat(100000)
        await connection.call(agent, 'Echo/__createShared__', [`e${tlsScheme}`])
        assert.ok(
          (await connection.call(agent, `Echo/e${tlsScheme}/text`, [text])) ===
            text
        )
        await agent.kill()
      })
    }

    it('names the host it looks for, as brokers may share an address', async () => {
      const fake = await FakeBroker.start({ isTls: true })
      for (const [host, servername] of [
        ['localhost', 'localhost'],
        // an address is no name
        ['127.0.0.1', false]
      ]) {
        const agent = new Agent(fake, [], { tlsScheme: 'mqtts', host })
        const info = `${agent.topic}/__agentInfo__`
        await until(() => fake.on(info).length, host)
        assert.equal(fake.connections.pop().servername, servername)
        await agent.kill()
      }
      await fake.end()
    })

    const unchecked = /certificate is not checked/

    it('is open to anybody who listens, and says so', async () => {
      const agent = new Agent(broker, [], { tlsScheme: 'mqtts' })
      await connection.ready(agent)
      assert.match(agent.log, unchecked)
      await agent.kill()
    })

    it('is established to a broker with a certificate it trusts', async () => {
      for (const [args, env] of [
        [['--ca-file', broker.certificate]],
        // what the system trusts, or rather what OpenSSL takes for that
        [['--verify-broker'], { SSL_CERT_FILE: broker.certificate }]
      ]) {
        for (const host of ['localhost', '127.0.0.1']) {
          const options = { tlsScheme: 'mqtts', host, env }
          const agent = new Agent(broker, args, options)
          await connection.ready(agent)
          assert.equal(await connection.call(agent, 'Counter/next', [1]), 2)
          assert.doesNotMatch(agent.log, unchecked)
          await agent.kill()
        }
      }
    })

    context('is refused, and tried again,', () => {
      const assertRefused = async (broker, args, reason, options) => {
        const agent = new Agent(broker, args, { tlsScheme: 'mqtts', ...options })
        await until(
          () => (agent.log.match(/try connect again/g) || []).length === 2,
          'a second trial'
        )
        assert.match(agent.log, reason)
        assert.ok(agent.isRunning)
        assert.ok(!agent.log.includes('[OK]'))
        await agent.kill()
      }

      it('when nobody vouches for the certificate', async () => {
        const stranger = await Broker.create({ tls: 'IP:127.0.0.1' })
        const reason = /broker's certificate: self.signed certificate/
        const before = broker.log.length
        await assertRefused(broker, ['--verify-broker'], reason)
        await assertRefused(
          broker,
          ['--ca-file', stranger.certificate],
          reason
        )
        await stranger.end()
        // not even its name did the agent tell
        assert.doesNotMatch(broker.log.slice(before), /New client connected/)
      })

      it('when the certificate is another host\'s', async () => {
        const other = await Broker.start({ tls: 'DNS:other,IP:127.0.0.2' })
        const args = ['--ca-file', other.certificate]
        await assertRefused(other, args, /certificate: IP address mismatch/)
        await assertRefused(other, args, /certificate: hostname mismatch/i, {
          host: 'localhost'
        })
        await other.end()
      })
    })

    it('is tried again after the broker was gone', async () => {
      const agent = new Agent(broker, [], { tlsScheme: 'mqtts' })
      await connection.ready(agent)
      await broker.kill()
      await wait(100)
      await broker.start()
      connection = await Connection.open(broker)
      await connection.ready(agent)
      assert.equal(await connection.call(agent, 'Counter/next', [1]), 2)
      await agent.kill()
    })
  })
})
