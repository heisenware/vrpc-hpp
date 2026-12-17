'use strict'

/* global describe, context, before, after, it */
const assert = require('assert').strict
const { Agent, Broker, Connection, until, wait } = require('../harness')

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
        for (const name of [`shared ${how}`, `other ${how}`]) {
          const value = await connection.call(agent, `Counter/${name}/value`)
          assert.equal(value, 0)
        }
        await other.end()
        await until(
          async () => (await alive()) === before + 1,
          'the other one to go as well'
        )
      })
    }
  })

  context('with a name that can not be part of a topic', () => {
    // Each has an agent of its own: it may not survive the one before
    for (const name of ['#', 'x#', 'x+', '+', 'x/y', '', '\n', '\0']) {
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
