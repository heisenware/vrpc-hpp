'use strict'

/* global describe, before, after, it */
const { VrpcClient } = require('vrpc')
const mqtt = require('mqtt')
const assert = require('assert')

const wait = ms => new Promise(resolve => setTimeout(resolve, ms))

describe('Testing calls that block or fail', () => {
  let client
  const states = { patient: [], strict: [] }

  before(async () => {
    client = new VrpcClient({
      broker: 'mqtt://broker',
      domain: 'test.blocking',
      timeout: 60000
    })
    client.on('agent', ({ agent, status }) => states[agent].push(status))
    await client.connect()
    await wait(500)
  })
  after(async () => {
    await client.end()
  })

  describe('(1) whatever a request does, the agent goes on', () => {
    let device
    it('answers a constructor that throws', async () => {
      await assert.rejects(
        client.create({
          agent: 'patient',
          className: 'Device',
          instance: 'bad',
          args: ['unknown']
        }),
        /no such device/
      )
    })
    it('answers a result that JSON can not represent', async () => {
      device = await client.create({
        agent: 'patient',
        className: 'Device',
        instance: 'survivor' // test-after-restart.js calls it again
      })
      await assert.rejects(device.name(), /Could not encode the result/)
    })
    it('ignores a malformed message', async () => {
      const raw = mqtt.connect('mqtt://broker')
      await new Promise(resolve => raw.on('connect', resolve))
      raw.publish('test.blocking/patient/Device/survivor/ping', 'no json')
      raw.publish('test.blocking/patient/Device/survivor/ping', '{"a":[]}')
      await wait(200)
      raw.end()
      assert.strictEqual(await device.ping(), 42)
    })
  })

  describe('(2) without options', () => {
    it('stays online during a call longer than the keepalive', async () => {
      const device = await client.getInstance('survivor')
      assert.strictEqual(await device.block(35), 35)
      assert.strictEqual(await device.ping(), 42)
      assert.deepStrictEqual(states.patient, ['online'])
    }).timeout(60000)
  })

  describe('(3) with --call-timeout 1 and --stuck-after 5', () => {
    let device
    before(async () => {
      device = await client.create({
        agent: 'strict',
        className: 'Device',
        instance: 'device'
      })
    })
    it('answers the call in time, and refuses those behind it', async () => {
      const call = assert.rejects(
        device.block(3),
        /call to 'device::block' timed out after 1 s/
      )
      const waiting = assert.rejects(device.ping(), /agent is busy/)
      await call
      await waiting
      await assert.rejects(device.ping(), /agent is busy/)
    })
    it('serves again once the call returned', async () => {
      await wait(2500)
      assert.strictEqual(await device.ping(), 42)
      assert.deepStrictEqual(states.strict, ['online'])
    })
    it('goes offline when a call is stuck', async () => {
      await assert.rejects(device.block(300), /timed out/)
      await wait(5000)
      // test.sh checks the exit code
      assert.strictEqual(states.strict[1], 'offline')
    })
  })
})
