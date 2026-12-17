'use strict'

/* global describe, beforeEach, afterEach, it */
const assert = require('assert').strict
const { Agent, FakeBroker, until, wait } = require('../harness')

const WINDOW = 1800

// Whether clients are still there after the agent was away (protocol, 8.3).
// Each holds an isolated instance, which lives as long as it.
describe('Clients that leave while the agent is away', () => {
  let broker
  let agent
  let requests
  beforeEach(async () => {
    requests = 0
    broker = await FakeBroker.start()
    agent = new Agent(broker, [], {
      env: { TEST_PRESENCE_WINDOW: String(WINDOW) }
    })
    await until(() => isAnnounced(), 'the agent')
  })
  afterEach(async () => {
    await agent.kill()
    await broker.end()
  })

  // Once per connection
  const isAnnounced = () =>
    broker.connections.length > 0 &&
    broker.on(`${agent.topic}/Tools/__classInfo__`).length ===
    broker.connections.length

  const call = async (client, target, a, more = {}) => {
    const i = ++requests
    const path = `${agent.topic}/Counter/${target}`
    broker.deliver(path, { a, i, s: client, v: 4, ...more })
    const answer = await until(
      () => broker.on(client).find(({ json }) => json.i === i),
      `the answer to ${target}`
    )
    return answer.json.r
  }
  const alive = () => call('test/observer/secret', '__static__/alive', [])

  // Makes clients with an instance each. Those that answer probes say so in
  // their requests.
  const enter = async (name, more = { p: `test/${name}` }) => {
    const client = `test/${name}/secret`
    await call(client, '__static__/__createIsolated__', [name], more)
    return client
  }

  const reconnect = async () => {
    broker.drop()
    const count = broker.connections.length
    await until(
      () => broker.connections.length > count && isAnnounced(),
      'the agent to be back'
    )
    return Date.now()
  }

  const probesOf = client => broker.on(`${client}/__probe__`)

  it('are not missed while it stays connected', async () => {
    const client = await enter('quiet')
    await wait(WINDOW + 300)
    assert.deepEqual(probesOf(client), [])
    assert.equal(await alive(), 1)
  })

  it('are asked three times, and then let go', async () => {
    const client = await enter('gone')
    const since = await reconnect()
    await until(() => probesOf(client).length === 3, 'three probes')
    assert.equal(await alive(), 1, 'let go before its time is over')
    await until(async () => (await alive()) === 0, 'it to be let go', WINDOW)
    assert.ok(Math.abs(Date.now() - since - WINDOW) < 400)
    const probes = probesOf(client)
    assert.equal(probes.length, 3)
    for (const [n, { json, retain, at }] of probes.entries()) {
      assert.deepEqual(json, { agent: agent.name, v: 4 })
      assert.equal(retain, false)
      assert.ok(Math.abs(at - since - (n * WINDOW) / 3) < 300)
    }
    // asked only when the answer can arrive
    const presence = `${client}/__clientInfo__`
    const [, second] = broker.subscriptions(presence)
    assert.ok(second.at <= probes[0].at)
    await until(
      () =>
        broker
          .all('unsubscribe')
          .some(({ unsubscriptions }) => unsubscriptions.includes(presence)),
      'it not to be watched any more'
    )
  })

  it('are told from those who show themselves', async () => {
    const answering = await enter('answering')
    const calling = await enter('calling')
    await enter('gone')
    await reconnect()
    await until(() => probesOf(calling).length === 1, 'the first probes')
    broker.deliver(`${answering}/__clientInfo__`, {
      status: 'online',
      clientId: 'test/answering',
      v: 4
    })
    // any request does
    assert.equal(await call(calling, 'calling/value', []), 0)
    await wait(WINDOW + 300)
    assert.equal(await alive(), 2)
    // nobody is asked again who has shown up
    assert.equal(probesOf(answering).length, 1)
    assert.equal(probesOf(calling).length, 1)
    assert.equal(await call(answering, 'answering/value', []), 0)
    // but after the next loss
    await reconnect()
    await until(async () => (await alive()) === 0, 'them to be let go')
  })

  it('are kept when they never said that they answer (AG-13)', async () => {
    const older = await enter('older', {})
    const odd = await enter('odd', { p: 42 })
    await reconnect()
    await wait(WINDOW + 300)
    assert.deepEqual([...probesOf(older), ...probesOf(odd)], [])
    assert.equal(await alive(), 2)
  })

  it('are kept when the broker hides them from the agent', async () => {
    const hidden = await enter('hidden')
    broker.refuses = topic => topic === `${hidden}/__clientInfo__`
    await reconnect()
    await wait(WINDOW + 300)
    assert.deepEqual(probesOf(hidden), [])
    assert.equal(await alive(), 1)
  })

  it('have their time again after another loss', async () => {
    const client = await enter('late')
    await reconnect()
    await until(() => probesOf(client).length === 3, 'three probes')
    const since = await reconnect()
    await until(() => probesOf(client).length === 5, 'two more')
    assert.equal(await alive(), 1)
    assert.ok(Date.now() - since < WINDOW)
    broker.deliver(`${client}/__clientInfo__`, { status: 'online' })
    await wait(WINDOW)
    assert.equal(await alive(), 1)
  })

  it('are not asked before the agent can hear their answers', async () => {
    // As long as the agent is away, plus half a second
    await agent.kill()
    agent = new Agent(broker, [], { env: { TEST_PRESENCE_WINDOW: '10500' } })
    const info = `${agent.topic}/__agentInfo__`
    await until(() => broker.on(info).length === 1, 'the agent')
    const [client, calling] = [await enter('client'), await enter('calling')]
    broker.drop()
    await until(() => broker.on(info).length === 2, 'the agent to be back')
    await until(() => probesOf(client).length === 1, 'the first probe')
    broker.isPatient = true
    broker.drop()
    const [connection] = broker.connections.slice(-1)
    const last = () => broker.connections[broker.connections.length - 1]
    await until(() => last() !== connection, 'the next connection')
    await wait(1000)
    assert.equal(probesOf(client).length, 1)
    // who called meanwhile need not be asked
    assert.equal(await call(calling, 'calling/value', []), 0)
    for (const packet of broker.all('subscribe')) {
      if (packet.connection === broker.connections.length) {
        broker.grant(packet.messageId)
      }
    }
    await until(() => probesOf(client).length === 2, 'the next probe')
    assert.equal(probesOf(calling).length, 1)
    assert.ok(probesOf(client)[1].at >= broker.on(info)[2].at)
  })

  it('are not missed with a window of zero', async () => {
    await agent.kill()
    agent = new Agent(broker, [], { env: { TEST_PRESENCE_WINDOW: '0' } })
    const info = `${agent.topic}/__agentInfo__`
    await until(() => broker.on(info).length === 1, 'the agent')
    const client = await enter('client')
    broker.drop()
    await until(() => broker.on(info).length === 2, 'the agent to be back')
    await wait(500)
    assert.deepEqual(probesOf(client), [])
    assert.equal(await alive(), 1)
  })

  it('are let go at once when they say goodbye', async () => {
    const client = await enter('leaving')
    await reconnect()
    await until(() => probesOf(client).length === 1, 'the first probe')
    broker.deliver(`${client}/__clientInfo__`, { status: 'offline' })
    await until(async () => (await alive()) === 0, 'it to be let go', 300)
    await wait(WINDOW)
    assert.equal(probesOf(client).length, 1)
  })

  it('lose their subscriptions as well', async () => {
    const client = 'test/listener/secret'
    const more = { p: 'test/listener' }
    await call(client, '__static__/__createShared__', ['shared'], more)
    await call(client, 'shared/onValue', [`__e__${client}/s1`], more)
    const value = await call('test/observer/secret', 'shared/increment', [])
    await until(() => broker.on(`${client}/s1`).length === value, 'the event')
    await reconnect()
    await wait(WINDOW + 300)
    await call('test/observer/secret', 'shared/increment', [])
    await wait(100)
    assert.equal(broker.on(`${client}/s1`).length, value)
  })
})
