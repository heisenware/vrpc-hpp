'use strict'

/* global describe, it */
const { VrpcClient } = require('vrpc')
const assert = require('assert')

describe('Testing the agent after the broker restarted', () => {
  it('still serves the instance test-blocking.js created', async () => {
    // the agent connects again after 3 seconds
    await new Promise(resolve => setTimeout(resolve, 5000))
    const client = new VrpcClient({
      broker: 'mqtt://broker',
      domain: 'test.blocking'
    })
    await client.connect()
    const device = await client.getInstance('survivor')
    assert.strictEqual(await device.ping(), 42)
    await client.end()
  }).timeout(20000)
})
