'use strict'

/* global describe, context, before, after, it */
const assert = require('assert').strict
const { Agent, Broker, Connection, until, wait } = require('../harness')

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
      broker = await Broker.start({ tls: true })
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
