'use strict'

/* global describe, before, after, it */
const assert = require('assert').strict
const os = require('os')
const {
  Agent,
  Broker,
  Connection,
  FakeBroker,
  until,
  wait
} = require('../harness')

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
        v: 4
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
    const slow = await FakeBroker.start({ isPatient: true })
    const early = new Agent(slow)
    try {
      await until(() => slow.all('subscribe').length, 'the subscriptions')
      await wait(300)
      const ids = slow.all('subscribe').map(({ messageId }) => messageId)
      ids.slice(1).forEach(messageId => slow.grant(messageId))
      await wait(300)
      assert.deepEqual(slow.all('publish'), [])
      slow.grant(ids[0])
      await until(() => slow.all('publish').length, 'the announcement')
      const [{ topic }] = slow.all('publish')
      assert.equal(topic, `${early.topic}/__agentInfo__`)
      assert.equal(slow.all('subscribe').length, ids.length)
    } finally {
      await early.kill()
      await slow.end()
    }
  })

  it('every class with its functions and their signatures', async () => {
    await newcomer(async later => {
      const info = await later.classInfo(agent, 'Counter')
      assert.ok(later.on(`${agent.topic}/Counter/__classInfoConcise__`)[0].retain)
      assert.equal(info.className, 'Counter')
      assert.equal(info.v, 4)
      assert.equal(info.meta, undefined)
      assert.deepEqual(info.memberFunctions.sort(), [
        'add-number',
        'increment',
        'later-string:number',
        'listeners',
        'on-string:string',
        'onValue-string',
        'value'
      ])
      assert.deepEqual(info.staticFunctions.sort(), [
        '__callAll__',
        '__callMatching__',
        '__createIsolated__-string',
        '__createIsolated__-string:number',
        '__createShared__-string',
        '__createShared__-string:number',
        '__delete__-string',
        'alive',
        'countdown-string:number',
        'next-number'
      ])
      for (const className of ['Device', 'Echo', 'Process', 'Thermometer']) {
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
    assert.deepEqual(declared.sort(), [
      'later-string:number',
      'listeners',
      'value'
    ])
  })

  it('which functions have events (CL-8)', async () => {
    const { meta } = await connection.classInfo(
      agent,
      'Thermometer',
      undefined,
      false
    )
    assert.deepEqual(meta['onValue-string'].ret, {
      type: 'Registration',
      description: ''
    })
  })

  it('an instance the program made itself, and serves it', async () => {
    const { instances } = await connection.classInfo(agent, 'Counter')
    assert.deepEqual(instances, ['made-by-the-program'])
    assert.equal(
      await connection.call(agent, 'Counter/made-by-the-program/increment'),
      1
    )
  })

  it('nothing of what an earlier version offered (AG-12)', async () => {
    const name = 'renewed'
    const level = kind => `test/${name}/${kind}`
    const info = className => ({ className, instances: ['old'], v: 4 })
    const retain = { retain: true }
    const observer = await Connection.open(broker)
    for (const kind of ['__classInfo__', '__classInfoConcise__']) {
      for (const klass of ['Old', 'Counter']) {
        observer.publish(level(`${klass}/${kind}`), info(klass), retain)
      }
      // somebody else's
      observer.publish(`test/another/Old/${kind}`, info('Old'), retain)
    }
    await observer.subscribe(`test/${name}/+/+`)
    await observer.subscribe('test/another/+/+')
    const before = observer.received.length
    assert.equal(before, 6)
    const renewed = new Agent(broker, [], { name })
    const messages = topic =>
      observer.on(topic).filter(it => observer.received.indexOf(it) >= before)
    await until(
      () => messages(level('Old/__classInfoConcise__')).length,
      'the old one to be cleared'
    )
    await observer.classInfo(renewed, 'Counter', ({ instances }) => {
      return instances.length === 0
    })
    // what is sent while the agent runs comes from one that runs
    observer.publish(level('Other/__classInfoConcise__'), info('Other'), retain)
    await wait(300)
    for (const kind of ['__classInfo__', '__classInfoConcise__']) {
      assert.deepEqual(messages(level(`Old/${kind}`)).map(m => m.text), [''])
      assert.deepEqual(messages(`test/another/Old/${kind}`), [])
      for (const { text } of messages(level(`Counter/${kind}`))) {
        assert.notEqual(text, '')
      }
    }
    assert.equal(messages(level('Other/__classInfoConcise__')).length, 1)
    await newcomer(async later => {
      await later.subscribe(`test/${name}/+/__classInfoConcise__`)
      await later.subscribe(`test/${name}/+/__classInfo__`)
      await wait(100)
      const classes = new Set(later.received.map(({ json }) => json.className))
      assert.ok(!classes.has('Old'))
      assert.ok(classes.has('Counter') && classes.has('Tools'))
    })
    assert.doesNotMatch(renewed.log, /ignored|invalid/)
    await observer.end()
    await renewed.kill()
  })

  const offline = {
    status: 'offline',
    hostname: os.hostname(),
    version: '1.2.3',
    v: 4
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
