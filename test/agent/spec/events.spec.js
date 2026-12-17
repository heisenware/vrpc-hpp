'use strict'

/* global describe, before, after, it */
const assert = require('assert').strict
const { Agent, Broker, Connection, until, wait } = require('../harness')

// Subscriptions on the wire (protocol, section 12). What they do to the bound
// code is checked in test/adapter/events.cpp.
describe('An event', () => {
  let broker
  let connection
  let other
  let agent
  before(async () => {
    broker = await Broker.start()
    connection = await Connection.open(broker)
    other = await Connection.open(broker)
    agent = new Agent(broker)
    await connection.ready(agent)
    for (const name of ['shared', 'silent', 'left', 'ended', 'deleted']) {
      await connection.call(agent, 'Thermometer/__createShared__', [name])
    }
  })
  after(async () => {
    await connection.end()
    await other.end()
    await agent.kill()
    await broker.end()
  })

  const idOf = (who, name) => `__e__${who.id}/${name}`
  const subscribe = (who, instance, name, options) =>
    who.request(
      agent,
      `Thermometer/${instance}/onValue`,
      [idOf(who, name)],
      options
    )
  const heard = (who, name) =>
    who.on(`${who.id}/${name}`).map(({ json }) => json)
  const set = (instance, value) =>
    connection.call(agent, `Thermometer/${instance}/set`, [value])
  const listeners = instance =>
    connection.call(agent, `Thermometer/${instance}/listeners`)

  it('reaches every subscription, after a greeting of its own', async () => {
    await set('shared', 21)
    for (const [who, name] of [
      [connection, 's1'],
      [connection, 's2'],
      [other, 's1'],
      [other, 's1']
    ]) {
      const { r, e } = await subscribe(who, 'shared', name)
      assert.deepEqual({ r, e }, { r: true, e: undefined })
    }
    assert.equal(await listeners('shared'), 1)
    await set('shared', 22)
    for (const [who, name] of [
      [connection, 's1'],
      [connection, 's2'],
      [other, 's1']
    ]) {
      const i = idOf(who, name)
      await until(() => heard(who, name).length === 2, 'both')
      assert.deepEqual(heard(who, name), [
        { a: [21], i, v: 4 },
        { a: [22], i, v: 4 }
      ])
    }
  })

  it('reaches nobody who withdrew (EV-14)', async () => {
    await subscribe(connection, 'silent', 'w1')
    await subscribe(other, 'silent', 'w1')
    for (const who of [connection, other]) {
      // any class will do
      const id = idOf(who, 'w1')
      assert.equal(
        await who.call(agent, 'Nobody/__unsubscribe__', [id]),
        true
      )
      await set('silent', 5)
    }
    await until(() => heard(other, 'w1').length === 2, 'the other one')
    await wait(100)
    assert.deepEqual(heard(connection, 'w1').map(({ a }) => a), [[0]])
    assert.deepEqual(heard(other, 'w1').map(({ a }) => a), [[0], [5]])
    assert.equal(await listeners('silent'), 0)
  })

  for (const [how, leave] of [
    ['leaves', client => client.end()],
    ['is cut off', client => client.drop()]
  ]) {
    it(`has no listener any more when its client ${how} (AG-11)`, async () => {
      const client = await Connection.open(broker)
      await subscribe(client, 'left', 's1')
      await subscribe(client, 'left', 's2')
      assert.equal(await listeners('left'), 1)
      await leave(client)
      await until(async () => (await listeners('left')) === 0, 'the release')
    })
  }

  it('has an end that is told (EV-17)', async () => {
    await subscribe(connection, 'ended', 'e1')
    await subscribe(other, 'ended', 'e1', { v: 3 })
    const list = await other.call(agent, 'Thermometer/ended/__registrations__')
    assert.equal(list.length, 1)
    assert.deepEqual(list[0].subscriptions, [
      { label: null, callAll: false },
      { label: null, callAll: false }
    ])
    assert.equal(
      await other.call(agent, 'Thermometer/ended/__end__', [
        'onValue',
        [],
        'somebody'
      ]),
      true
    )
    await until(() => heard(connection, 'e1').length === 2, 'the notice')
    assert.deepEqual(heard(connection, 'e1')[1], {
      end: { reason: 'ended', by: 'somebody', context: 'ended' },
      i: idOf(connection, 'e1'),
      v: 4
    })
    await wait(100)
    assert.equal(heard(other, 'e1').length, 1)
    assert.equal(await listeners('ended'), 0)
  })

  it('ends without a word when its instance is deleted (INST-6)', async () => {
    await subscribe(connection, 'deleted', 'd1')
    await connection.call(agent, 'Thermometer/__delete__', ['deleted'])
    await wait(100)
    assert.equal(heard(connection, 'd1').length, 1)
    // and is not there in a new one of that name
    await connection.call(agent, 'Thermometer/__createShared__', ['deleted'])
    assert.equal(await listeners('deleted'), 0)
  })

  it('is answered in full, error included', async () => {
    const { e } = await connection.request(agent, 'Counter/__registrations__', [])
    assert.equal(e, undefined)
    await assert.rejects(
      connection.call(agent, 'Nobody/__registrations__'),
      { message: 'Could not find context: Nobody' }
    )
    await connection.call(agent, 'Counter/__createShared__', ['c'])
    await connection.call(agent, 'Counter/c/on', ['x', idOf(connection, 'o1')])
    await assert.rejects(
      connection.call(agent, 'Counter/c/on', ['y', idOf(connection, 'o1')]),
      /^Error: Subscription id already held here by on/
    )
  })
})
