'use strict'

/* global describe, before, beforeEach, after, afterEach, it */
const assert = require('assert').strict
const { Agent, Broker, Connection, until, wait } = require('../harness')

// See "Calls that block" in docs/agent.md
describe('A call that blocks', () => {
  let broker
  let connection
  let agent
  before(async () => {
    broker = await Broker.start()
  })
  beforeEach(async () => {
    connection = await Connection.open(broker)
  })
  afterEach(async () => {
    await connection.end()
    await agent.kill()
  })
  after(() => broker.end())

  const start = async (args, options) => {
    agent = new Agent(broker, args, options)
    await connection.ready(agent)
    await connection.call(agent, 'Device/__createShared__', ['device'])
  }
  const block = ms =>
    connection.call(agent, 'Device/device/block', [ms], { ms: 60000 })
  const ping = () => connection.call(agent, 'Device/device/ping')

  it('may take longer than the keepalive, the agent stays online', async () => {
    await start([])
    const waiting = block(35000)
    await wait(100)
    const behind = connection.call(agent, 'Device/device/ping', [], {
      ms: 60000
    })
    assert.equal(await waiting, 35000)
    assert.equal(await behind, 42)
    assert.deepEqual(connection.statuses(agent), ['online'])
  }).timeout(60000)

  it('is answered after --call-timeout, those behind it as well', async () => {
    await start(['--call-timeout', '0.5'])
    const blocking = assert.rejects(block(2000), {
      message: "call to 'device::block' timed out after 0.5 s"
    })
    const behind = assert.rejects(ping(), /^Error: agent is busy/)
    await blocking
    await behind
    // until it returns
    await assert.rejects(ping(), /^Error: agent is busy/)
    await until(() => ping().then(() => true, () => false), 'it to return')
    assert.deepEqual(connection.statuses(agent), ['online'])
    // its late result went to nobody
    const answers = connection
      .on(connection.id)
      .filter(({ json }) => json.r === 2000)
    assert.equal(answers.length, 0)
  })

  it('answers a call to all that was confirmed already, too', async () => {
    await start(['--call-timeout', '0.5'])
    const callAll = async () => {
      const promise = await connection.call(agent, 'Device/__callAll__', [
        'block',
        1000
      ])
      const answer = await until(
        () => connection.on(connection.id).find(({ json }) => json.i === promise),
        'the second answer'
      )
      return answer.json.e
    }
    const overdue = "call to 'Device::__callAll__' timed out after 0.5 s"
    const errors = await Promise.all([callAll(), callAll()])
    assert.deepEqual(errors, [
      { message: overdue },
      { message: `agent is busy: ${overdue}` }
    ])
    // before it is confirmed it is refused like any other
    await assert.rejects(callAll(), /^Error: agent is busy/)
  })

  it('does not keep anybody from withdrawing a subscription', async () => {
    await start(['--call-timeout', '0.3', '--max-queued-calls', '1'])
    await connection.call(agent, 'Thermometer/__createShared__', ['t'])
    const ids = [1, 2].map(n => `__e__${connection.id}/s${n}`)
    for (const id of ids) {
      await connection.call(agent, 'Thermometer/t/onValue', [id])
    }
    const blocking = assert.rejects(block(1000), /timed out/)
    const unsubscribe = id =>
      connection.call(agent, 'Thermometer/__unsubscribe__', [id])
    // one waits when the call is overdue, one comes after that
    const waiting = unsubscribe(ids[0])
    await blocking
    assert.deepEqual(await Promise.all([waiting, unsubscribe(ids[1])]), [
      true,
      true
    ])
    assert.equal(await connection.call(agent, 'Thermometer/t/listeners'), 0)
  })

  it('lets no more than --max-queued-calls wait', async () => {
    await start(['--max-queued-calls', '2'])
    const blocking = block(1000)
    await wait(200)
    const behind = [ping(), ping()]
    await assert.rejects(ping(), {
      message: 'agent is busy: 2 calls are waiting already'
    })
    assert.equal(await blocking, 1000)
    assert.deepEqual(await Promise.all(behind), [42, 42])
    assert.equal(await ping(), 42)
  })

  it('ends the process after --stuck-after', async () => {
    await start(['--stuck-after', '1'])
    block(60000).catch(() => {})
    assert.equal(await agent.ended, 70)
    await connection.agentInfo(agent, 'offline')
  })

  it('does not end it when on_stuck says so', async () => {
    await start(['--stuck-after', '0.5'], { env: { TEST_KEEP_STUCK: '1' } })
    assert.equal(await block(1300), 1300)
    const asked = agent.log.match(/kept in spite of Device\/device\/block/g)
    assert.equal(asked.length, 2)
    assert.equal(await ping(), 42)
    assert.ok(agent.isRunning)
  })
})
