'use strict'

/* global describe, context, before, after, it */
const assert = require('assert').strict
const {
  Agent,
  Broker,
  Connection,
  FakeBroker,
  until,
  wait
} = require('../harness')

// Instances and their lifetime (protocol, section 10)
describe('Instances', () => {
  let broker
  let connection
  let agent
  before(async () => {
    broker = await Broker.start()
    connection = await Connection.open(broker)
    agent = new Agent(broker)
    await connection.ready(agent)
  })
  after(async () => {
    await connection.end()
    await agent.kill()
    await broker.end()
  })

  const alive = () => connection.call(agent, 'Counter/alive')
  const create = (to, kind, ...args) =>
    to.call(agent, `Counter/__create${kind}__`, args)
  const remove = (to, name) => to.call(agent, 'Counter/__delete__', [name])
  // The agent no longer listens to it, so nobody answers
  const assertUnserved = name =>
    assert.rejects(
      connection.request(agent, `Counter/${name}/value`, [], { ms: 300 }),
      /^Error: Waited 300 ms for the answer/
    )

  context('that are shared', () => {
    it('are announced, and served to everybody', async () => {
      const other = await Connection.open(broker)
      assert.equal(await create(connection, 'Shared', 'shared', 5), 'shared')
      for (const isConcise of [true, false]) {
        await other.classInfo(
          agent,
          'Counter',
          ({ instances }) => instances.includes('shared'),
          isConcise
        )
      }
      assert.equal(await other.call(agent, 'Counter/shared/increment'), 6)
      assert.equal(await connection.call(agent, 'Counter/shared/value'), 6)
      await other.end()
      assert.equal(await connection.call(agent, 'Counter/shared/value'), 6)
    })

    it('stay as they are when created again', async () => {
      const before = await alive()
      await create(connection, 'Shared', 'again', 5)
      assert.equal(await create(connection, 'Shared', 'again', 9), 'again')
      assert.equal(await connection.call(agent, 'Counter/again/value'), 5)
      assert.equal(await alive(), before + 1)
    })

    it('are destroyed and no longer announced once deleted', async () => {
      const before = await alive()
      await create(connection, 'Shared', 'short-lived', 5)
      const lists = isListed => ({ instances }) =>
        instances.includes('short-lived') === isListed
      await connection.classInfo(agent, 'Counter', lists(true))
      assert.equal(await remove(connection, 'short-lived'), true)
      await connection.classInfo(agent, 'Counter', lists(false))
      assert.equal(await alive(), before)
      await assertUnserved('short-lived')
      assert.equal(await remove(connection, 'short-lived'), false)
      // the name is free again
      await create(connection, 'Shared', 'short-lived', 7)
      assert.equal(await connection.call(agent, 'Counter/short-lived/value'), 7)
    })

    it('leave nothing behind when their constructor throws', async () => {
      const before = await alive()
      await assert.rejects(create(connection, 'Shared', 'failed', -1), {
        message: 'counts from zero'
      })
      assert.equal(await alive(), before)
      const { instances } = await connection.classInfo(agent, 'Counter')
      assert.ok(!instances.includes('failed'))
      assert.equal(await create(connection, 'Shared', 'failed', 1), 'failed')
    })
  })

  context('that are isolated', () => {
    it('are served but not announced', async () => {
      assert.equal(
        await create(connection, 'Isolated', 'isolated', 5),
        'isolated'
      )
      assert.equal(await connection.call(agent, 'Counter/isolated/value'), 5)
      // makes the agent announce the class after the isolated one was there
      await create(connection, 'Shared', 'announced')
      const { instances } = await connection.classInfo(
        agent,
        'Counter',
        ({ instances }) => instances.includes('announced')
      )
      assert.ok(!instances.includes('isolated'))
    })

    it('belong to their client (INST-3)', async () => {
      const other = await Connection.open(broker)
      await create(connection, 'Isolated', 'mine', 5)
      const refused = {
        message: "Instance 'mine' is isolated to another connection"
      }
      await assert.rejects(other.call(agent, 'Counter/mine/value'), refused)
      await assert.rejects(create(other, 'Isolated', 'mine'), refused)
      await assert.rejects(remove(other, 'mine'), refused)
      assert.equal(await create(connection, 'Isolated', 'mine'), 'mine')
      assert.equal(await connection.call(agent, 'Counter/mine/value'), 5)
      await other.end()
      assert.equal(await connection.call(agent, 'Counter/mine/value'), 5)
    })

    it('go even when their client leaves before they are there', async () => {
      await connection.call(agent, 'Device/__createShared__', ['slow'])
      const before = await alive()
      const blocking = connection.call(agent, 'Device/slow/block', [1000])
      const client = await Connection.open(broker)
      client.publish(`${agent.topic}/Counter/__static__/__createIsolated__`, {
        a: ['orphan'],
        i: 1,
        s: client.id
      })
      await wait(300)
      await client.end()
      await blocking
      await until(async () => (await alive()) === before, 'the orphan to go')
      await create(connection, 'Isolated', 'orphan')
    })

    it('can be deleted by their client', async () => {
      const before = await alive()
      await create(connection, 'Isolated', 'deleted')
      assert.equal(await alive(), before + 1)
      assert.equal(await remove(connection, 'deleted'), true)
      assert.equal(await alive(), before)
      await assertUnserved('deleted')
    })

    for (const [how, leave] of [
      ['leaves', client => client.end()],
      ['is cut off', client => client.drop()]
    ]) {
      it(`go when their client ${how}, the others stay`, async () => {
        const before = await alive()
        const client = await Connection.open(broker)
        const other = await Connection.open(broker)
        await create(client, 'Isolated', `first ${how}`)
        await create(client, 'Isolated', `second ${how}`)
        await create(client, 'Shared', `shared ${how}`)
        await create(other, 'Isolated', `other ${how}`)
        assert.equal(await alive(), before + 4)
        await leave(client)
        await until(
          async () => (await alive()) === before + 2,
          'the two isolated ones to go'
        )
        await assertUnserved(`first ${how}`)
        for (const [owner, name] of [
          [connection, `shared ${how}`],
          [other, `other ${how}`]
        ]) {
          assert.equal(await owner.call(agent, `Counter/${name}/value`), 0)
        }
        await other.end()
        await until(
          async () => (await alive()) === before + 1,
          'the other one to go as well'
        )
      })
    }
  })

  it('stay shared or isolated (INST-4)', async () => {
    await create(connection, 'Shared', 'is-shared')
    await create(connection, 'Isolated', 'is-isolated')
    await assert.rejects(create(connection, 'Isolated', 'is-shared'), {
      message: "Instance 'is-shared' exists as a shared instance"
    })
    await assert.rejects(create(connection, 'Shared', 'is-isolated'), {
      message: "Instance 'is-isolated' exists as an isolated instance"
    })
  })

  it('are deleted through their own class (INST-6)', async () => {
    await create(connection, 'Shared', 'counter')
    await assert.rejects(
      connection.call(agent, 'Echo/__delete__', ['counter']),
      { message: "Instance 'counter' is not of class 'Echo'" }
    )
    assert.equal(await connection.call(agent, 'Counter/counter/value'), 0)
  })

  it('are announced when something changed, not otherwise (AG-7)', async () => {
    const observer = await Connection.open(broker)
    const topic = `${agent.topic}/+/__classInfoConcise__`
    await observer.subscribe(topic)
    // one per class is retained
    await until(() => observer.received.length === 6, 'the class infos')
    const changes = async action => {
      const before = observer.received.length
      await action()
      await observer.call(agent, 'Counter/next', [1])
      return observer.received
        .slice(before)
        .filter(({ topic }) => topic.endsWith('__classInfoConcise__')).length
    }
    for (const [count, action] of [
      [1, () => create(connection, 'Shared', 'told')],
      [0, () => create(connection, 'Shared', 'told', 1)],
      [0, () => connection.call(agent, 'Echo/__createShared__', ['told'])],
      [0, () => create(connection, 'Shared', 'failed', -1).catch(() => {})],
      [0, () => remove(connection, 'nobody')],
      [1, () => remove(connection, 'told')],
      [0, () => create(connection, 'Isolated', 'hidden')],
      [0, () => remove(connection, 'hidden')]
    ]) {
      assert.equal(await changes(action), count, String(action))
    }
    await observer.end()
  })

  it('come and go as the program wants, too', async () => {
    const change = (kind, name) =>
      connection.call(agent, 'Process/change', [`__${kind}__`, name])
    const lists = isListed => ({ instances }) =>
      instances.includes('its own') === isListed
    await change('createShared', 'its own')
    await connection.classInfo(agent, 'Counter', lists(true))
    assert.equal(await connection.call(agent, 'Counter/its own/increment'), 1)
    await change('delete', 'its own')
    await connection.classInfo(agent, 'Counter', lists(false))
    await assertUnserved('its own')
    // without an owner it is there for everybody
    await change('createIsolated', 'for all')
    assert.equal(await connection.call(agent, 'Counter/for all/increment'), 1)
  })

  it('make the agent watch their client, as long as it has any (AG-10)', async () => {
    const fake = await FakeBroker.start()
    const watching = new Agent(fake)
    const client = 'test/somebody/secret'
    const presence = `${client}/__clientInfo__`
    const request = (name, a) =>
      fake.deliver(`${watching.topic}/Counter/__static__/__${name}__`, {
        a,
        i: name,
        s: client
      })
    const count = () => [
      fake
        .all('subscribe')
        .filter(({ subscriptions: [{ topic }] }) => topic === presence).length,
      fake
        .all('unsubscribe')
        .filter(({ unsubscriptions: [topic] }) => topic === presence).length
    ]
    const becomes = (...counts) =>
      until(() => String(count()) === String(counts), `${counts}`).catch(() =>
        assert.deepEqual(count(), counts)
      )
    try {
      await until(() => fake.all('publish').length, 'the agent')
      // nothing came of it
      request('createIsolated', ['bad', -1])
      await becomes(1, 1)
      request('createIsolated', ['one'])
      request('createIsolated', ['two'])
      request('createShared', ['three'])
      request('delete', ['one'])
      await wait(300)
      assert.deepEqual(count(), [2, 1])
      request('delete', ['two'])
      await becomes(2, 2)
      // left, and came back with the same id
      request('createIsolated', ['four'])
      await becomes(3, 2)
      fake.deliver(presence, { status: 'offline' })
      await becomes(3, 3)
      request('createIsolated', ['four'])
      await becomes(4, 3)
      // a subscription counts as well
      request('delete', ['four'])
      await becomes(4, 4)
      const subscription = `__e__${client}/s1`
      fake.deliver(`${watching.topic}/Counter/three/onValue`, {
        a: [subscription],
        i: 'subscribe',
        s: client
      })
      await becomes(5, 4)
      fake.deliver(`${watching.topic}/Nobody/__static__/__unsubscribe__`, {
        a: [subscription],
        i: 'unsubscribe',
        s: client
      })
      await becomes(5, 5)
    } finally {
      await watching.kill()
      await fake.end()
    }
  })

  context('with a name that can not be part of a topic', () => {
    // Each has an agent of its own: it may not survive the one before
    for (const name of ['#', 'x#', 'x+', '+', 'x/y', 'x*', '', '\n', '\0']) {
      it(`are refused: ${JSON.stringify(name)}`, async () => {
        const victim = new Agent(broker)
        await connection.ready(victim)
        await connection.call(victim, 'Counter/__createShared__', ['good'])
        await assert.rejects(
          connection.call(victim, 'Counter/__createShared__', [name], {
            ms: 2000
          }),
          { message: `Invalid instance name: ${JSON.stringify(name)}` }
        )
        assert.deepEqual(connection.statuses(victim), ['online'])
        // and every call is executed once
        for (const value of [1, 2, 3]) {
          assert.equal(
            await connection.call(victim, 'Counter/good/increment'),
            value
          )
        }
        await victim.kill()
      })
    }
  })

  it('can not be named like a class', async () => {
    await assert.rejects(create(connection, 'Shared', 'Echo'), {
      message: 'Invalid instance name: "Echo" is the name of a class'
    })
  })
})
