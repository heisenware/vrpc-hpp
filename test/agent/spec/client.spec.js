'use strict'

/* global describe, before, after, it */
const assert = require('assert').strict
const os = require('os')
const { VrpcClient } = require('vrpc')
const { Agent, Broker, until, wait } = require('../harness')

// The reference client (vrpc-js) with agents of this library
describe('The JavaScript client', () => {
  const domain = 'test.client'
  const events = []
  let broker
  let client
  let first
  let second
  before(async () => {
    broker = await Broker.start()
    first = new Agent(broker, [], { domain })
    second = new Agent(broker, [], { domain })
    client = new VrpcClient({ broker: broker.url, domain, timeout: 5000 })
    for (const event of ['agent', 'class', 'instanceNew', 'instanceGone']) {
      client.on(event, (...args) => events.push([event, ...args]))
    }
    await client.connect()
    const isThere = agent =>
      client.getAvailableClasses({ agent: agent.name }).length === 6
    await until(() => isThere(first) && isThere(second), 'both agents')
  })
  after(async () => {
    await client.end()
    await first.kill()
    await second.kill()
    await broker.end()
  })

  const seen = (event, check) =>
    until(
      () => events.find(([name, ...args]) => name === event && check(...args)),
      `the event ${event}`
    )

  it('finds agents, classes and functions', async () => {
    assert.deepEqual(client.getAvailableAgents().sort(), [
      first.name,
      second.name
    ])
    for (const { name: agent } of [first, second]) {
      await seen('agent', info => {
        return (
          info.agent === agent &&
          info.status === 'online' &&
          info.hostname === os.hostname()
        )
      })
      assert.deepEqual(client.getAvailableClasses({ agent }).sort(), [
        'Counter',
        'Device',
        'Echo',
        'Process',
        'Thermometer',
        'Tools'
      ])
    }
    const where = { agent: first.name, className: 'Device' }
    assert.deepEqual(client.getAvailableMemberFunctions(where).sort(), [
      'block',
      'fail',
      'fail_oddly',
      'name',
      'ping',
      'tell'
    ])
  })

  it('calls a class that has nothing to create', async () => {
    const value = await client.callStatic({
      agent: first.name,
      className: 'Tools',
      functionName: 'twice',
      args: [4]
    })
    assert.equal(value, 8)
  })

  it('calls static functions', async () => {
    const where = { agent: first.name, className: 'Counter' }
    const value = await client.callStatic({
      ...where,
      functionName: 'next',
      args: [41]
    })
    assert.equal(value, 42)
    const ticks = []
    await client.callStatic({
      ...where,
      functionName: 'countdown',
      args: [tick => ticks.push(tick), 1]
    })
    await until(() => ticks.length, 'the callback')
    assert.deepEqual(ticks, [1])
  })

  it('creates, uses and deletes shared instances', async () => {
    const where = { agent: first.name, className: 'Counter' }
    const one = await client.create({ ...where, instance: 'one' })
    const two = await client.create({ ...where, instance: 'two', args: [41] })
    assert.equal(await one.increment(), 1)
    assert.equal(await two.increment(), 42)
    await seen('instanceNew', names => names.includes('one'))
    await seen('instanceNew', names => names.includes('two'))
    assert.deepEqual(client.getAvailableInstances(where).sort(), ['one', 'two'])
    // the same name on another agent is another instance
    const elsewhere = await client.create({
      agent: second.name,
      className: 'Counter',
      instance: 'three'
    })
    assert.equal(await elsewhere.increment(), 1)
    const same = await client.getInstance('two', where)
    assert.equal(await same.value(), 42)

    assert.equal(await client.delete('one', where), true)
    await seen('instanceGone', names => names.includes('one'))
    await until(
      () => client.getAvailableInstances(where).length === 1,
      'the instance to go'
    )
  })

  it('creates and deletes isolated instances', async () => {
    const where = { agent: second.name, className: 'Counter' }
    const alive = () => client.callStatic({ ...where, functionName: 'alive' })
    const before = await alive()
    const named = await client.create({
      ...where,
      instance: 'mine',
      isIsolated: true
    })
    const unnamed = await client.create({
      ...where,
      args: [41],
      isIsolated: true
    })
    assert.equal(await named.increment(), 1)
    assert.equal(await unnamed.increment(), 42)
    assert.ok(!client.getAvailableInstances(where).includes('mine'))
    assert.equal(await alive(), before + 2)
    assert.equal(await client.delete('mine', where), true)
    assert.equal(await alive(), before + 1)
  })

  it('leaves no isolated instance behind', async () => {
    const where = { agent: second.name, className: 'Counter' }
    const alive = () => client.callStatic({ ...where, functionName: 'alive' })
    const before = await alive()
    const other = new VrpcClient({ broker: broker.url, domain })
    await other.connect()
    await other.create({ ...where, isIsolated: true })
    assert.equal(await alive(), before + 1)
    await other.end()
    await until(async () => (await alive()) === before, 'it to go')
  })

  it('receives callbacks and events', async () => {
    const counter = await client.create({
      agent: first.name,
      className: 'Counter',
      instance: 'calling',
      args: [5]
    })
    const late = []
    await counter.later(value => late.push(value), 50)
    await until(() => late.length, 'the callback')
    assert.deepEqual(late, [5])

    const values = []
    const named = []
    await counter.onValue(value => values.push(value))
    await counter.on('value', value => named.push(value))
    await counter.increment()
    await counter.increment()
    await until(() => named.length === 2, 'the events')
    assert.deepEqual(values, [6, 7])
    assert.deepEqual(named, [6, 7])
  })

  it('shares a listener, and ends it with the last one', async () => {
    const where = { agent: first.name, className: 'Thermometer' }
    const mine = await client.create({ ...where, instance: 'shared' })
    await mine.set(21)
    const other = new VrpcClient({ broker: broker.url, domain })
    await other.connect()
    const theirs = await other.getInstance('shared', where)
    const heard = { one: [], two: [], other: [] }
    const one = value => heard.one.push(value)
    const two = value => heard.two.push(value)
    await mine.onValue(one)
    await mine.onValue(two)
    await theirs.onValue(value => heard.other.push(value))
    assert.equal(await mine.listeners(), 1)
    await mine.set(22)
    await until(() => heard.other.length === 2, 'the greeting and the event')
    assert.deepEqual(heard, { one: [21, 22], two: [21, 22], other: [21, 22] })

    await client.unsubscribe(one)
    await other.end()
    await mine.set(23)
    await until(() => heard.two.length === 3, 'the event')
    assert.deepEqual(heard.one, [21, 22])
    assert.equal(await mine.listeners(), 1)
    await client.unsubscribe(two)
    await until(async () => (await mine.listeners()) === 0, 'the release')
  })

  it('calls all instances, or a selection of them', async () => {
    const where = { agent: first.name, className: 'Thermometer' }
    for (const instance of ['hall-1', 'hall-2', 'yard']) {
      await client.create({ ...where, instance })
    }
    const all = { ...where, functionName: 'listeners' }
    const everybody = await client.callAll(all)
    assert.ok(everybody.length >= 3)
    assert.deepEqual(await client.callAll({ ...all, instances: 'hall-*' }), [
      { id: 'hall-1', val: 0 },
      { id: 'hall-2', val: 0 }
    ])
    const mixed = await client.callAll({
      className: 'Thermometer',
      functionName: 'listeners',
      agent: [first.name, second.name],
      instances: ['yard', 'hall-2']
    })
    assert.deepEqual(mixed, [
      { agent: first.name, id: 'hall-2', val: 0 },
      { agent: first.name, id: 'yard', val: 0 }
    ])

    const heard = []
    const listener = (id, value) => heard.push([id, value])
    await client.callAll({
      ...where,
      functionName: 'onValue',
      args: [listener],
      instances: 'hall-*'
    })
    await until(() => heard.length === 2, 'both greetings')
    const hall = await client.getInstance('hall-1', where)
    const yard = await client.getInstance('yard', where)
    await yard.set(5)
    await hall.set(6)
    await until(() => heard.length === 3, 'the event')
    assert.deepEqual(heard, [['hall-1', 0], ['hall-2', 0], ['hall-1', 6]])
    await client.unsubscribe(listener)
    await until(async () => (await hall.listeners()) === 0, 'the release')
  })

  it('lists registrations, ends them, and hears of it', async () => {
    const where = {
      agent: first.name,
      className: 'Thermometer',
      instance: 'ending'
    }
    const thermometer = await client.create(where)
    const ended = []
    client.on('ended', (id, reason, by) => ended.push({ reason, by }))
    await thermometer.onValue(() => {})
    const [registration] = await client.getRegistrations(where)
    assert.equal(registration.function, 'onValue')
    assert.equal(registration.state, 'live')
    assert.equal(registration.subscriptions.length, 1)
    assert.equal(
      await client.endRegistration({
        ...where,
        functionName: 'onValue',
        by: 'the test'
      }),
      true
    )
    await until(() => ended.length, 'the notice')
    assert.deepEqual(ended, [{ reason: 'ended', by: 'the test' }])
    assert.equal(await thermometer.listeners(), 0)
    assert.deepEqual(await client.getRegistrations(where), [])
  })

  it('hears of every event once, whatever happens in between', async () => {
    const stormy = await Broker.start()
    const domain = 'test.storm'
    const env = { TEST_INSTANCE: 'x' }
    let agent = new Agent(stormy, [], { domain, env })
    const args = ['-a', agent.name]
    const loyal = new VrpcClient({ broker: stormy.url, domain, timeout: 5000 })
    const events = []
    for (const event of ['lost', 'healed']) {
      loyal.on(event, () => events.push(event))
    }
    await loyal.connect()
    const where = { agent: agent.name }
    const heard = { Counter: [], Thermometer: [] }
    const counter = await loyal.getInstance('x', {
      ...where,
      className: 'Counter'
    })
    const thermometer = await loyal.getInstance('t-x', {
      ...where,
      className: 'Thermometer'
    })
    await counter.onValue(value => heard.Counter.push(value))
    await thermometer.onValue(value => heard.Thermometer.push(value))
    const hearsOnce = async value => {
      // back once both answer
      await until(
        () => thermometer.listeners().then(n => n === 1, () => false),
        'the subscription',
        20000
      )
      heard.Counter = []
      heard.Thermometer = []
      const next = await counter.increment()
      await thermometer.set(value)
      await until(() => heard.Counter.length && heard.Thermometer.length, 'both')
      await wait(100)
      assert.deepEqual(heard, { Counter: [next], Thermometer: [value] })
      assert.equal(await counter.listeners(), 1)
      assert.equal(await thermometer.listeners(), 1)
    }
    await hearsOnce(1)
    // the broker is gone for a while, with both connections
    await stormy.kill()
    await stormy.start()
    await hearsOnce(2)
    // the agent starts anew, and knows nothing of anybody
    await agent.kill()
    await until(() => events.includes('lost'), 'the loss')
    agent = new Agent(stormy, args, { domain, env })
    await until(() => events.includes('healed'), 'the subscriptions to return')
    await hearsOnce(3)
    await loyal.end()
    await agent.kill()
    await stormy.end()
  }).timeout(60000)

  it('keeps its own instances unless it left while the agent was away', async () => {
    const stormy = await Broker.start()
    const env = { TEST_PRESENCE_WINDOW: '9000' }
    const agent = new Agent(stormy, [], { domain, env })
    const where = { agent: agent.name, className: 'Counter' }
    const [staying, leaving] = await Promise.all(
      ['staying', 'leaving'].map(async instance => {
        const client = new VrpcClient({
          broker: stormy.url,
          domain,
          timeout: 5000
        })
        await client.connect()
        const counter = await client.create({
          ...where,
          instance,
          isIsolated: true
        })
        return { client, counter }
      })
    )
    const alive = () =>
      staying.client
        .callStatic({ ...where, functionName: 'alive' })
        .catch(() => undefined)
    assert.equal(await alive(), 2)
    await stormy.kill()
    await leaving.client.end()
    await stormy.start()
    await until(async () => (await alive()) === 1, 'the other to go', 25000)
    await wait(1000)
    assert.equal(await staying.counter.increment(), 1)
    await staying.client.end()
    await agent.kill()
    await stormy.end()
  }).timeout(60000)

  it('receives errors', async () => {
    const where = { agent: first.name, className: 'Counter' }
    const device = await client.create({
      agent: first.name,
      className: 'Device',
      instance: 'device'
    })
    await assert.rejects(device.fail(), /no such device/)
    await assert.rejects(
      client.create({ ...where, instance: 'bad', args: [-1] }),
      /counts from zero/
    )
  })

  it('forgets an agent only when that is offline', async () => {
    const leaving = new Agent(broker, [], { domain })
    await seen('class', info => {
      return info.agent === leaving.name && info.className === 'Process'
    })
    assert.equal(await client.unregisterAgent(leaving.name), false)
    assert.equal(await client.unregisterAgent('nobody'), false)
    await leaving.kill()
    await seen('agent', info => {
      return info.agent === leaving.name && info.status === 'offline'
    })
    assert.equal(await client.unregisterAgent(leaving.name), true)
    const newcomer = new VrpcClient({ broker: broker.url, domain })
    await newcomer.connect()
    await until(
      () => newcomer.getAvailableAgents().length === 2,
      'the other agents'
    )
    const known = newcomer.getAvailableAgents({ mustBeOnline: false })
    assert.ok(!known.includes(leaving.name))
    await newcomer.end()
  })
})
