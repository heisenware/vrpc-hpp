'use strict'

/* global describe, before, after, it */
const assert = require('assert').strict
const net = require('net')
const os = require('os')
const mqttPacket = require('mqtt-packet')
const { Agent, Broker, Connection, until, wait } = require('../harness')

// What an agent publishes about itself (protocol, section 7)
describe('An agent announces', () => {
  let broker
  let connection
  let agent
  before(async () => {
    broker = await Broker.start()
    connection = await Connection.open(broker)
    agent = new Agent(broker, ['-v', '1.2.3'], {
      env: { TEST_INSTANCE: 'made-by-the-program' }
    })
    await connection.ready(agent)
  })
  after(async () => {
    await connection.end()
    await agent.kill()
    await broker.end()
  })

  // Somebody who comes later
  const newcomer = async check => {
    const later = await Connection.open(broker)
    try {
      return await check(later)
    } finally {
      await later.end()
    }
  }

  it('that it is online, for those who come later as well', async () => {
    await newcomer(async later => {
      assert.deepEqual(await later.agentInfo(agent), {
        status: 'online',
        hostname: os.hostname(),
        version: '1.2.3',
        v: 3
      })
      assert.ok(later.on(`${agent.topic}/__agentInfo__`)[0].retain)
    })
  })

  it('that it is online only when it can be called', async () => {
    const agents = Array.from({ length: 10 }, () => new Agent(broker))
    try {
      await Promise.all(
        agents.map(async agent => {
          await connection.agentInfo(agent)
          await connection.call(agent, 'Counter/next', [1], { ms: 2000 })
        })
      )
    } finally {
      await Promise.all(agents.map(agent => agent.kill()))
    }
  })

  it('nothing before the broker answered all its subscriptions', async () => {
    const received = []
    let answer
    const slow = net.createServer(socket => {
      answer = packet => socket.write(mqttPacket.generate(packet))
      const parser = mqttPacket.parser()
      parser.on('packet', packet => {
        received.push(packet)
        if (packet.cmd === 'connect') {
          answer({ cmd: 'connack', returnCode: 0, sessionPresent: false })
        }
      })
      socket.on('data', data => parser.parse(data))
      socket.on('error', () => {})
    })
    await new Promise(resolve => slow.listen(0, '127.0.0.1', resolve))
    const { port } = slow.address()
    const early = new Agent({ url: `mqtt://127.0.0.1:${port}` })
    const all = cmd => received.filter(packet => packet.cmd === cmd)
    try {
      await until(() => all('subscribe').length, 'the subscriptions')
      await wait(300)
      const ids = all('subscribe').map(({ messageId }) => messageId)
      const suback = messageId =>
        answer({ cmd: 'suback', messageId, granted: [0] })
      ids.slice(1).forEach(suback)
      await wait(300)
      assert.deepEqual(all('publish'), [])
      suback(ids[0])
      await until(() => all('publish').length, 'the announcement')
      assert.equal(all('publish')[0].topic, `${early.topic}/__agentInfo__`)
      assert.equal(all('subscribe').length, ids.length)
    } finally {
      await early.kill()
      slow.close()
    }
  })

  it('every class with its functions and their signatures', async () => {
    await newcomer(async later => {
      const info = await later.classInfo(agent, 'Counter')
      assert.ok(later.on(`${agent.topic}/Counter/__classInfoConcise__`)[0].retain)
      assert.equal(info.className, 'Counter')
      assert.equal(info.v, 3)
      assert.equal(info.meta, undefined)
      assert.deepEqual(info.memberFunctions.sort(), [
        'add-number',
        'increment',
        'later-string:number',
        'on-string:string',
        'onValue-string',
        'value'
      ])
      assert.deepEqual(info.staticFunctions.sort(), [
        '__createIsolated__-string',
        '__createIsolated__-string:number',
        '__createShared__-string',
        '__createShared__-string:number',
        '__delete__-string',
        'alive',
        'countdown-string:number',
        'next-number'
      ])
      for (const className of ['Device', 'Echo', 'Process']) {
        await later.classInfo(agent, className)
      }
    })
  })

  it('a class that has nothing but static functions, and serves it', async () => {
    const { memberFunctions, staticFunctions, meta } =
      await connection.classInfo(agent, 'Tools', undefined, false)
    assert.deepEqual(memberFunctions, [])
    assert.deepEqual(staticFunctions, ['twice-number'])
    assert.deepEqual(meta, {})
    assert.equal(await connection.call(agent, 'Tools/twice', [4]), 8)
  })

  it('the same with documentation for those who want it', async () => {
    await newcomer(async later => {
      const concise = await later.classInfo(agent, 'Counter')
      const { meta, ...rest } = await later.classInfo(
        agent,
        'Counter',
        undefined,
        false
      )
      assert.ok(later.on(`${agent.topic}/Counter/__classInfo__`)[0].retain)
      assert.deepEqual(rest, concise)
      assert.deepEqual(meta['add-number'], {
        description: 'adds to the value',
        params: [
          {
            name: 'amount',
            optional: true,
            default: 1,
            description: 'how much'
          }
        ],
        ret: { type: 'number', description: 'the new value' }
      })
    })
  })

  it('which functions change nothing', async () => {
    const { meta } = await connection.classInfo(
      agent,
      'Counter',
      undefined,
      false
    )
    const declared = Object.keys(meta).filter(name => meta[name].nosideeffects)
    assert.deepEqual(declared.sort(), ['later-string:number', 'value'])
  })

  it('an instance the program made itself, and serves it', async () => {
    const { instances } = await connection.classInfo(agent, 'Counter')
    assert.deepEqual(instances, ['made-by-the-program'])
    assert.equal(
      await connection.call(agent, 'Counter/made-by-the-program/increment'),
      1
    )
  })

  const offline = {
    status: 'offline',
    hostname: os.hostname(),
    version: '1.2.3',
    v: 3
  }

  it('that it is offline when it ends', async () => {
    const ending = new Agent(broker, ['-v', '1.2.3'])
    await connection.ready(ending)
    connection.publish(`${ending.topic}/Process/__static__/end`, {
      a: [],
      i: 1,
      s: connection.id
    })
    assert.equal(await ending.ended, 0)
    assert.deepEqual(await connection.agentInfo(ending, 'offline'), offline)
    await newcomer(later => later.agentInfo(ending, 'offline'))
  })

  it('that it is offline when it dies', async () => {
    const dying = new Agent(broker, ['-v', '1.2.3'])
    await connection.ready(dying)
    await dying.kill()
    assert.deepEqual(await connection.agentInfo(dying, 'offline'), offline)
    await newcomer(later => later.agentInfo(dying, 'offline'))
  })
})
