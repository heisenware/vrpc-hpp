'use strict'

/* global describe, context, before, after, it */
const assert = require('assert').strict
const { Agent, Broker, Connection, until } = require('../harness')

// One-shot callbacks and events (protocol, sections 9.3 and 12)
describe('A callback', () => {
  let broker
  let connection
  let agent
  before(async () => {
    broker = await Broker.start()
    connection = await Connection.open(broker)
    agent = new Agent(broker)
    await connection.ready(agent)
    await connection.call(agent, 'Counter/__createShared__', ['counter'])
  })
  after(async () => {
    await connection.end()
    await agent.kill()
    await broker.end()
  })

  const calls = (to, topic, id) =>
    to.on(topic).filter(({ json }) => json.i === id).map(({ json }) => json.a)

  it('reaches the sender of the request', async () => {
    await connection.call(agent, 'Counter/countdown', ['__f__count', 3])
    await until(
      () => calls(connection, connection.id, '__f__count').length === 3,
      'three callbacks'
    )
    assert.deepEqual(calls(connection, connection.id, '__f__count'), [
      [3],
      [2],
      [1]
    ])
  })

  it('may come late and from another thread', async () => {
    await connection.call(agent, 'Counter/counter/later', ['__f__later', 100])
    await until(
      () => calls(connection, connection.id, '__f__later').length,
      'the callback'
    )
  })

  it('carries its arguments, its id and nothing of the request', async () => {
    const event = `${connection.id}/plain`
    for (const [topic, id] of [
      [connection.id, '__f__plain'],
      [event, `__e__${event}`]
    ]) {
      await connection.call(agent, 'Counter/countdown', [id, 1])
      const message = await until(
        () => connection.on(topic).find(({ json }) => json.i === id),
        'the callback'
      )
      assert.deepEqual(message.json, { a: [1], i: id, v: 4 })
    }
  })

  context('that JSON can not represent', () => {
    const received = id =>
      connection.received.filter(({ json }) => json.i === id)
    before(() =>
      connection.call(agent, 'Device/__createShared__', ['device'])
    )

    it('is told to a receiver of protocol 4 (CALL-10, EV-22)', async () => {
      const event = `${connection.id}/told`
      for (const [what, id, topic] of [
        ['callback', '__f__told', connection.id],
        ['event', `__e__${event}`, event]
      ]) {
        await connection.call(agent, 'Device/device/tell', [id, false])
        const [message] = await until(() => {
          const messages = received(id)
          return messages.length && messages
        }, 'the notice')
        assert.equal(message.topic, topic)
        assert.deepEqual(Object.keys(message.json).sort(), ['e', 'i', 'v'])
        assert.match(
          message.json.e.message,
          new RegExp(`^The arguments of this ${what} cannot be encoded as JSON: `)
        )
      }
    })

    it('is not sent to an older one, who would not understand', async () => {
      const old = { v: 3 }
      await connection.call(agent, 'Device/device/tell', ['__f__old', false], old)
      // what comes after it has arrived
      await connection.call(agent, 'Device/device/tell', ['__f__new', true], old)
      await until(() => received('__f__new').length, 'the next callback')
      assert.deepEqual(received('__f__old'), [])
    })
  })

  it('of an event reaches the topic its id names', async () => {
    const other = await Connection.open(broker)
    const subscribe = async (to, topicId) => {
      const topic = `${to.id}/${topicId}`
      const id = `__e__${topic}`
      await to.call(agent, 'Counter/events/onValue', [id])
      return () => calls(to, topic, id)
    }
    await connection.call(agent, 'Counter/__createShared__', ['events'])
    const first = await subscribe(connection, 's1')
    const second = await subscribe(connection, 's2')
    const third = await subscribe(other, 's1')
    await connection.call(agent, 'Counter/events/increment')
    await connection.call(agent, 'Counter/events/increment')
    for (const events of [first, second, third]) {
      await until(() => events().length === 2, 'two events')
      assert.deepEqual(events(), [[1], [2]])
    }
    // and none of them comes as an answer
    assert.ok(
      connection
        .on(connection.id)
        .every(({ json }) => !String(json.i).startsWith('__e__'))
    )
    await other.end()
  })
})
