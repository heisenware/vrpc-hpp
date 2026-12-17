'use strict'

/* global describe, context, before, after, it */
const assert = require('assert').strict
const { Agent, Broker, Connection } = require('../harness')

// Requests and answers (protocol, sections 6 and 9)
describe('A call', () => {
  let broker
  let connection
  let agent
  before(async () => {
    broker = await Broker.start()
    connection = await Connection.open(broker)
    agent = new Agent(broker)
    await connection.ready(agent)
    await connection.call(agent, 'Counter/__createShared__', ['counter'])
    await connection.call(agent, 'Echo/__createShared__', ['echo'])
    await connection.call(agent, 'Device/__createShared__', ['device'])
  })
  after(async () => {
    await connection.end()
    await agent.kill()
    await broker.end()
  })

  context('is answered', () => {
    it('with the result of a static function', async () => {
      assert.equal(await connection.call(agent, 'Counter/next', [41]), 42)
    })

    it('with the result of a member function', async () => {
      assert.equal(await connection.call(agent, 'Counter/counter/add', [5]), 5)
      assert.equal(await connection.call(agent, 'Counter/counter/value'), 5)
    })

    it('with text and structures as they were sent', async () => {
      const text = 'Fräse "1"\n\t日本語 🙂'
      assert.equal(await connection.call(agent, 'Echo/echo/text', [text]), text)
      const readings = [
        { unit: 'bar', value: 1.5 },
        { unit: '°C', value: -3 }
      ]
      assert.deepEqual(
        await connection.call(agent, 'Echo/echo/readings', [readings]),
        readings
      )
    })

    it('when it carries a megabyte', async () => {
      const text = 'x'.repeat(1024 * 1024)
      const result = await connection.call(agent, 'Echo/echo/text', [text])
      assert.ok(result === text)
    })

    it('with the id of the request, whatever that is', async () => {
      for (const i of ['some-id', 17, { a: [1] }]) {
        const answer = await connection.request(agent, 'Counter/next', [1], { i })
        assert.deepEqual(answer.i, i)
        assert.equal(answer.r, 2)
        assert.equal(answer.v, 3)
      }
    })

    it('once, and in the order of the requests', async () => {
      const ids = Array.from({ length: 200 }, (_, index) => `order-${index}`)
      await connection.call(agent, 'Counter/__createShared__', ['ordered'])
      await Promise.all(
        ids.map(i =>
          connection.request(agent, 'Counter/ordered/increment', [], { i })
        )
      )
      const answers = connection
        .on(connection.id)
        .filter(({ json }) => String(json.i).startsWith('order-'))
      assert.deepEqual(answers.map(({ json }) => json.i), ids)
      assert.deepEqual(answers.map(({ json }) => json.r), ids.map((_, n) => n + 1))
    })

    it('to nobody but the one who asked', async () => {
      const other = await Connection.open(broker)
      await connection.call(agent, 'Counter/next', [1])
      await other.call(agent, 'Counter/next', [1])
      assert.equal(other.on(other.id).length, 1)
      await other.end()
    })
  })

  it('reaches what its topic says, not what its content says', async () => {
    // A broker authorizes topics, it does not read contents
    const result = await connection.call(agent, 'Counter/next', [1], {
      c: 'Process',
      f: 'end'
    })
    assert.equal(result, 2)
    assert.ok(agent.isRunning)
  })

  context('is answered with an error', () => {
    it('when the function throws', async () => {
      await assert.rejects(connection.call(agent, 'Device/device/fail'), {
        message: 'no such device'
      })
    })

    it('when the function throws something odd', async () => {
      await assert.rejects(connection.call(agent, 'Device/device/fail_oddly'), {
        message: 'Unknown exception'
      })
    })

    it('when the arguments do not fit', async () => {
      await assert.rejects(connection.call(agent, 'Counter/next', ['1']), {
        message: 'Could not find function: next-string'
      })
      await assert.rejects(connection.call(agent, 'Counter/next', []))
      await assert.rejects(connection.call(agent, 'Counter/next', { x: 1 }))
      await assert.rejects(connection.call(agent, 'Counter/next', [1.5]), {
        message: /^1\.5 does not fit/
      })
    })

    it('when JSON can not represent the result', async () => {
      await assert.rejects(
        connection.call(agent, 'Device/device/name'),
        /Could not encode the result/
      )
    })
  })

  context('that makes no sense does not harm the agent:', () => {
    // Still online, and never was anything else
    const assertUnharmed = async () => {
      const result = await connection
        .call(agent, 'Counter/next', [1], { ms: 2000 })
        .catch(error => error)
      const statuses = connection.statuses(agent)
      assert.deepEqual(statuses, ['online'], 'it lost its connection')
      assert.equal(result, 2)
    }
    const topic = () => `${agent.topic}/Counter/__static__/next`

    it('no JSON, or not what a request looks like', async () => {
      for (const payload of ['no json', '', '5', '[]', 'null', '{"a":[1]}']) {
        connection.publish(topic(), payload)
      }
      connection.publish(topic(), { a: [1], i: 1, s: 5 })
      await assertUnharmed()
    })

    it('a sender that is no topic', async () => {
      connection.publish(topic(), { a: [1], i: 1, s: '' })
      await assertUnharmed()
      connection.publish(topic(), { a: [1], i: 1, s: 'test/#' })
      await assertUnharmed()
      connection.publish(topic(), { a: [1], i: 1, s: 'test/\n/x' })
      await assertUnharmed()
      // whose presence the agent would subscribe to
      connection.publish(`${agent.topic}/Counter/__static__/__createIsolated__`, {
        a: ['nobodys'],
        i: 1,
        s: 'test/#'
      })
      await assertUnharmed()
    })

    it('an event that is no topic', async () => {
      for (const id of ['__e__#', '__e__', '__e__test/\0/x']) {
        connection.publish(`${agent.topic}/Counter/__static__/countdown`, {
          a: [id, 2],
          i: 1,
          s: connection.id
        })
        await assertUnharmed()
      }
    })
  })
})
