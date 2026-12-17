'use strict'

/* global describe, context, before, after, it */
const assert = require('assert').strict
const { Agent, Broker, Connection, until } = require('../harness')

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
        assert.deepEqual(answer, { r: 2, i, v: 4 })
      }
    })

    it('with the version of the agent, not of the request (MSG-6)', async () => {
      for (const v of [2, 3, undefined]) {
        const { v: answered } = await connection.request(
          agent,
          'Counter/next',
          [1],
          { v }
        )
        assert.equal(answered, 4)
      }
    })

    it('with nothing the request brought along (MSG-6)', async () => {
      const brought = { r: 'result', e: 'error', more: 1, i: 'brought' }
      assert.deepEqual(
        await connection.request(agent, 'Counter/next', [1], brought),
        { r: 2, i: 'brought', v: 4 }
      )
      assert.deepEqual(
        await connection.request(agent, 'Device/device/fail', [], {
          ...brought,
          i: 'again'
        }),
        { e: { message: 'no such device' }, i: 'again', v: 4 }
      )
    })

    it('without a result when the function has none (MSG-6)', async () => {
      assert.deepEqual(
        await connection.request(agent, 'Counter/countdown', ['__f__x', 0], {
          i: 'void'
        }),
        { i: 'void', v: 4 }
      )
    })

    it('without arguments as if there were none (MSG-3)', async () => {
      const { r } = await connection.request(agent, 'Counter/alive', undefined, {
        a: undefined
      })
      assert.equal(typeof r, 'number')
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

  context('to all instances', () => {
    // Resolves with both answers
    const callAll = async (className, args, special = '__callAll__') => {
      const first = await connection.request(
        agent,
        `${className}/${special}`,
        args
      )
      assert.match(first.r, new RegExp(`^__p__${special}-.{8}-\\d+$`))
      const [, second] = await until(() => {
        const messages = connection
          .on(connection.id)
          .map(({ json }) => json)
          .filter(({ r, i }) => r === first.r || i === first.r)
        return messages.length > 1 && messages
      }, 'the second answer')
      assert.equal(second.i, first.r)
      assert.equal(second.v, 4)
      return second
    }

    before(async () => {
      for (const [name, value] of [['line-1', 1], ['line-2', 2], ['pump', 3]]) {
        await connection.call(agent, 'Counter/__createShared__', [name, value])
      }
      for (const name of ['device-1', 'device-2']) {
        await connection.call(agent, 'Device/__createShared__', [name])
      }
    })

    it('is answered as a promise, with one entry for each (ALL-2)', async () => {
      const { r, e } = await callAll('Counter', ['value'])
      assert.equal(e, undefined)
      const values = Object.fromEntries(r.map(({ id, val }) => [id, val]))
      assert.equal(values['line-1'], 1)
      assert.equal(values.pump, 3)
      assert.equal(r.length, Object.keys(values).length)
    })

    it('reaches those that match (ALL-4)', async () => {
      for (const [selection, names] of [
        ['line-*', ['line-1', 'line-2']],
        [['pump', '*-1'], ['line-1', 'pump']],
        ['nobody', []]
      ]) {
        const { r } = await callAll(
          'Counter',
          [selection, 'value'],
          '__callMatching__'
        )
        assert.deepEqual(r.map(({ id }) => id), names)
      }
    })

    it('tells which ones failed', async () => {
      const { r } = await callAll(
        'Device',
        ['device-*', 'fail'],
        '__callMatching__'
      )
      const err = { message: 'no such device' }
      assert.deepEqual(r, [{ id: 'device-1', err }, { id: 'device-2', err }])
    })

    it('tells whose result JSON can not represent (MSG-8)', async () => {
      await connection.call(agent, 'Echo/__createShared__', ['good'])
      const { r } = await callAll(
        'Device',
        [['device-1'], 'name'],
        '__callMatching__'
      )
      assert.equal(r.length, 1)
      assert.equal(r[0].id, 'device-1')
      assert.match(
        r[0].err.message,
        /^The result cannot be encoded as JSON: /
      )
    })

    it('is confirmed at once, however long it takes (CALL-6)', async () => {
      // A client waits for the first answer only so long
      const start = Date.now()
      connection.publish(`${agent.topic}/Device/device/block`, {
        a: [1000],
        i: 'block',
        s: connection.id
      })
      const { r } = await connection.request(
        agent,
        'Device/__callMatching__',
        ['device-*', 'block', 500]
      )
      assert.match(r, /^__p__/)
      assert.ok(Date.now() - start < 500)
      const second = await until(
        () => connection.on(connection.id).find(({ json }) => json.i === r),
        'the second answer'
      )
      assert.ok(Date.now() - start >= 2000)
      assert.deepEqual(second.json.r, [
        { id: 'device-1', val: 500 },
        { id: 'device-2', val: 500 }
      ])
    })

    it('is refused when it makes no sense', async () => {
      assert.deepEqual((await callAll('Counter', ['nothing'])).e, {
        message: 'Could not find function: nothing'
      })
      const { e } = await callAll('Counter', ['', 'value'], '__callMatching__')
      assert.match(e.message, /^Invalid selection: ""/)
    })

    it('has ids no other agent uses (CALL-6)', async () => {
      const other = new Agent(broker)
      await connection.ready(other)
      const ids = []
      for (const asked of [agent, agent, other]) {
        const { r } = await connection.request(asked, 'Counter/__callAll__', [
          'value'
        ])
        ids.push(r.split('-')[1])
      }
      assert.equal(ids[0], ids[1])
      assert.notEqual(ids[0], ids[2])
      await other.kill()
    })
  })

  it('shows that its sender is there, on any class (AG-14)', async () => {
    for (const className of ['Counter', 'Nobody']) {
      const i = `present-${className}`
      assert.deepEqual(
        await connection.request(agent, `${className}/__present__`, [], { i }),
        { r: true, i, v: 4 }
      )
    }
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
        message: 'Could not find function: next-string, there is next-number'
      })
      await assert.rejects(connection.call(agent, 'Counter/next', []), {
        message: 'Could not find function: next, there is next-number'
      })
      await assert.rejects(connection.call(agent, 'Counter/next', [1.5]), {
        message: /^1\.5 does not fit/
      })
    })

    it('when JSON can not represent the result (MSG-8)', async () => {
      await assert.rejects(
        connection.call(agent, 'Device/device/name'),
        /The result cannot be encoded as JSON/
      )
    })

    it('when the arguments are no list (MSG-3)', async () => {
      for (const a of [{ x: 1 }, 'x', 1, null]) {
        await assert.rejects(connection.call(agent, 'Counter/next', a), {
          message: 'The arguments of a request must be an array'
        })
      }
    })

    it('when the class does not list the function (CALL-1)', async () => {
      for (const name of [
        'nothing',
        '__delete__',
        'next', // a static one
        'add-number' // how it is listed, not how it is called
      ]) {
        for (const args of [[], [1]]) {
          await assert.rejects(
            connection.call(agent, `Counter/counter/${name}`, args),
            { message: `Could not find function: ${name}` }
          )
        }
      }
    })

    it('when an event is not one of the sender (EV-1)', async () => {
      const { id } = connection
      for (const topic of [
        'test/victim/secret/x',
        `${agent.topic}/__agentInfo__`,
        `${id}`,
        `${id}/`,
        `${id}/a/b`,
        `${id}//a`,
        `${id}/+`,
        `${id}/\0`,
        '#',
        ''
      ]) {
        await assert.rejects(
          connection.call(agent, 'Counter/countdown', [`__e__${topic}`, 1]),
          {
            message:
              "A subscription id must name a topic under its sender's connection id"
          }
        )
      }
      assert.deepEqual(connection.statuses(agent), ['online'])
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
      await assertUnharmed()
    })

    it('a sender that is no connection of its domain (MSG-2)', async () => {
      const alive = await connection.call(agent, 'Counter/alive')
      // Everything the agent sends
      const observer = await Connection.open(broker)
      await observer.subscribe('#')
      await observer.call(agent, 'Counter/next', [1])
      const before = observer.received.length
      const senders = [
        `${agent.topic}/__agentInfo__`,
        'other.domain/x/y',
        'test/x',
        'test/x/y/z',
        'test//y',
        'test/x/',
        '/x/y',
        'test/+/y',
        'test/x/\n',
        // longer than a topic may be
        `test/${'x'.repeat(32766)}/${'y'.repeat(32766)}`,
        '#',
        '',
        42,
        null
      ]
      for (const s of senders) {
        connection.publish(
          `${agent.topic}/Counter/__static__/__createIsolated__`,
          { a: ['nobodys'], i: 'ignored', s }
        )
      }
      await assertUnharmed()
      assert.equal(await connection.call(agent, 'Counter/alive'), alive)
      const answers = observer.received
        .slice(before)
        .filter(({ topic, json }) => {
          return json.i === 'ignored' && topic.split('/').length !== 5
        })
      assert.deepEqual(answers, [])
      await observer.end()
    })
  })
})
