'use strict'

/* global describe, before, after, it */
const assert = require('assert').strict
const os = require('os')
const { VrpcClient } = require('vrpc')
const { Agent, Broker, until } = require('../harness')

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
      client.getAvailableClasses({ agent: agent.name }).length === 5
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
