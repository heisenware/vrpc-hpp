'use strict'

// Starts a broker and agents as processes of their own, and talks to them in
// plain MQTT: what the specs check is what is on the wire, not what a client
// library makes of it.

const { spawn, spawnSync } = require('child_process')
const crypto = require('crypto')
const fs = require('fs')
const net = require('net')
const os = require('os')
const path = require('path')
const mqtt = require('mqtt')
const mqttPacket = require('mqtt-packet')

// Set by test.sh
const { TEST_AGENT, TEST_AGENT_TLS, TEST_LABEL = 'vrpc-hpp-test' } = process.env
const BROKER_IMAGE = 'eclipse-mosquitto:2.0.22'

// Everything that runs, to end it even when a test failed half way
const running = new Set()

const wait = ms => new Promise(resolve => setTimeout(resolve, ms))

/** Resolves with what check() returns once that is truthy */
async function until (check, what, ms = 10000) {
  const end = Date.now() + ms
  for (;;) {
    const value = await check()
    if (value) return value
    if (Date.now() > end) throw new Error(`Waited ${ms} ms for ${what}`)
    await wait(20)
  }
}

function freePort () {
  return new Promise((resolve, reject) => {
    const server = net.createServer()
    server.on('error', reject)
    server.listen(0, '127.0.0.1', () => {
      const { port } = server.address()
      server.close(() => resolve(port))
    })
  })
}

const hasMosquitto = !spawnSync('mosquitto', ['-h']).error

/** A mosquitto, the installed one or else one in Docker */
class Broker {
  /**
   * @param {Object} [options]
   * @param {Object} [options.users] Passwords by name; without, anybody may in
   * @param {Boolean} [options.tls] Listen with TLS as well
   */
  static async create ({ users, tls } = {}) {
    const broker = new Broker()
    broker.port = await freePort()
    broker.tlsPort = tls && (await freePort())
    broker.url = `mqtt://127.0.0.1:${broker.port}`
    broker._dir = fs.mkdtempSync(path.join(os.tmpdir(), 'vrpc-broker-'))
    broker._configure(users)
    return broker
  }

  static async start (options) {
    const broker = await Broker.create(options)
    await broker.start()
    return broker
  }

  _configure (users) {
    const inBroker = file =>
      hasMosquitto ? path.join(this._dir, file) : `/mosquitto/config/${file}`
    const listen = (port, inside) =>
      hasMosquitto ? `listener ${port} 127.0.0.1` : `listener ${inside}`
    const lines = [listen(this.port, 1883)]
    if (this.tlsPort) {
      const { status, stderr } = spawnSync(
        'openssl',
        'req -x509 -newkey rsa:2048 -nodes -days 1 -subj /CN=localhost -keyout key.pem -out cert.pem'.split(' '),
        { cwd: this._dir }
      )
      if (status !== 0) throw new Error(`No certificate: ${stderr}`)
      fs.chmodSync(path.join(this._dir, 'key.pem'), 0o644)
      lines.push(
        listen(this.tlsPort, 8883),
        `certfile ${inBroker('cert.pem')}`,
        `keyfile ${inBroker('key.pem')}`
      )
    }
    if (users) {
      const entries = Object.entries(users).map(([name, password]) => {
        const salt = crypto.randomBytes(12)
        const hash = crypto.pbkdf2Sync(password, salt, 101, 64, 'sha512')
        return `${name}:$7$101$${salt.toString('base64')}$${hash.toString('base64')}\n`
      })
      fs.writeFileSync(path.join(this._dir, 'users'), entries.join(''))
      lines.push('allow_anonymous false', `password_file ${inBroker('users')}`)
    } else {
      lines.push('allow_anonymous true')
    }
    fs.writeFileSync(
      path.join(this._dir, 'mosquitto.conf'),
      lines.join('\n') + '\n'
    )
  }

  async start () {
    this.log = ''
    if (hasMosquitto) {
      this._process = spawn('mosquitto', [
        '-c',
        path.join(this._dir, 'mosquitto.conf')
      ])
    } else {
      this._name = `vrpc-broker-${crypto.randomBytes(4).toString('hex')}`
      const { uid, gid } = os.userInfo()
      const ports = ['-p', `127.0.0.1:${this.port}:1883`]
      if (this.tlsPort) ports.push('-p', `127.0.0.1:${this.tlsPort}:8883`)
      this._process = spawn('docker', [
        ...['run', '--rm', '--name', this._name, '--label', TEST_LABEL],
        ...['-u', `${uid}:${gid}`, '-v', `${this._dir}:/mosquitto/config:ro`],
        ...ports,
        BROKER_IMAGE
      ])
    }
    running.add(this)
    const log = data => {
      this.log += data
    }
    this._process.stdout.on('data', log)
    this._process.stderr.on('data', log)
    await until(() => / running/.test(this.log), 'the broker', 30000).catch(
      error => {
        throw new Error(`${error.message}, it said:\n${this.log}`)
      }
    )
  }

  /** Ends without a word, as after a power failure */
  async kill () {
    const ended = new Promise(resolve => this._process.once('close', resolve))
    if (this._name) spawnSync('docker', ['kill', this._name])
    else this._process.kill('SIGKILL')
    await ended
    this._process = null
    running.delete(this)
  }

  async end () {
    if (this._process) await this.kill()
    fs.rmSync(this._dir, { recursive: true, force: true })
  }
}

/**
 * Stands in for a broker and for all clients towards a single agent, to see
 * what the agent sends to the broker itself
 */
class FakeBroker {
  /**
   * @param {Object} [options]
   * @param {Boolean} [options.isPatient] Grants subscriptions only when told
   */
  static async start ({ isPatient } = {}) {
    const broker = new FakeBroker()
    broker._received = []
    broker._server = net.createServer(socket => {
      broker._socket = socket
      const parser = mqttPacket.parser()
      parser.on('packet', packet => {
        const { cmd, messageId } = packet
        broker._received.push(packet)
        if (cmd === 'connect') broker._send({ cmd: 'connack', returnCode: 0 })
        if (cmd === 'subscribe' && !isPatient) broker.grant(messageId)
        if (cmd === 'unsubscribe') broker._send({ cmd: 'unsuback', messageId })
      })
      socket.on('data', data => parser.parse(data))
      socket.on('error', () => {})
    })
    await new Promise(resolve => broker._server.listen(0, '127.0.0.1', resolve))
    broker.url = `mqtt://127.0.0.1:${broker._server.address().port}`
    running.add(broker)
    return broker
  }

  _send (packet) {
    this._socket.write(mqttPacket.generate(packet))
  }

  /** The packets of one kind the agent sent, oldest first */
  all (cmd) {
    return this._received.filter(packet => packet.cmd === cmd)
  }

  grant (messageId) {
    this._send({ cmd: 'suback', messageId, granted: [0] })
  }

  /** Delivers a message to the agent */
  deliver (topic, payload) {
    this._send({ cmd: 'publish', topic, payload: JSON.stringify(payload) })
  }

  async end () {
    running.delete(this)
    if (this._socket) this._socket.destroy()
    await new Promise(resolve => this._server.close(resolve))
  }
}

let agents = 0

/** An agent process. It answers connections of its own domain only. */
class Agent {
  /**
   * @param {Broker} broker
   * @param {String[]} [args] Further arguments of its command line
   * @param {Object} [options]
   * @param {String} [options.domain]
   * @param {Object} [options.env] See agent.cpp
   * @param {String} [options.tlsScheme] Connects with TLS
   */
  constructor (broker, args = [], { domain = 'test', env, tlsScheme } = {}) {
    const program = tlsScheme ? TEST_AGENT_TLS : TEST_AGENT
    if (!program) throw new Error('No agent to test, run test/agent/test.sh')
    this.name = `agent${++agents}`
    this.domain = domain
    this.topic = `${this.domain}/${this.name}`
    this.log = ''
    const url = tlsScheme
      ? `${tlsScheme}://127.0.0.1:${broker.tlsPort}`
      : broker.url
    this._process = spawn(
      program,
      ['-d', this.domain, '-a', this.name, '-b', url, ...args],
      { env: { ...process.env, ...env } }
    )
    const log = data => {
      this.log += data
    }
    this._process.stdout.on('data', log)
    this._process.stderr.on('data', log)
    running.add(this)
    /** Resolves with its exit code, or with the signal that ended it */
    this.ended = new Promise(resolve => {
      this._process.on('close', (code, signal) => {
        running.delete(this)
        this.isRunning = false
        resolve(signal || code)
      })
    })
    this.isRunning = true
  }

  async kill () {
    this._process.kill('SIGKILL')
    return this.ended
  }
}

/** A connection that speaks the protocol by hand */
class Connection {
  /**
   * @param {Broker} broker
   * @param {Object} [options]
   * @param {String} [options.domain]
   * @param {String} [options.id] That of an earlier one, which comes back
   * @param {String} [options.username]
   * @param {String} [options.password]
   */
  static async open (broker, options = {}) {
    const connection = new Connection()
    const id = crypto.randomBytes(8).toString('hex')
    const { domain = 'test' } = options
    connection.id = options.id || `${domain}/${id}/${crypto.randomUUID()}`
    connection.received = []
    connection._count = 0
    connection._client = mqtt.connect(broker.url, {
      clientId: id,
      reconnectPeriod: 0,
      username: options.username,
      password: options.password,
      will: {
        topic: `${connection.id}/__clientInfo__`,
        payload: JSON.stringify({ status: 'offline' })
      }
    })
    await new Promise((resolve, reject) => {
      connection._client.once('connect', resolve)
      connection._client.once('error', reject)
      connection._client.once('close', () => reject(new Error('no broker')))
    })
    connection._client.removeAllListeners('close')
    connection._client.on('message', (topic, data, packet) => {
      const text = data.toString()
      connection.received.push({
        topic,
        text,
        json: text && JSON.parse(text),
        qos: packet.qos,
        retain: packet.retain
      })
    })
    await connection.subscribe(connection.id)
    await connection.subscribe(`${connection.id}/+`)
    return connection
  }

  async subscribe (topic, qos = 0) {
    await this._client.subscribeAsync(topic, { qos })
  }

  /** What arrived on a topic, newest last */
  on (topic) {
    return this.received.filter(message => message.topic === topic)
  }

  publish (topic, payload) {
    this._client.publish(
      topic,
      typeof payload === 'string' ? payload : JSON.stringify(payload)
    )
  }

  /**
   * Sends a request and resolves with the answer: { r, i, v } or { e, i, v }
   * @param {Agent} agent
   * @param {String} target <class>/<instance>/<function>, or
   *   <class>/<function> for a static one
   */
  async request (agent, target, args = [], { i, ms, ...more } = {}) {
    const tokens = target.split('/')
    if (tokens.length === 2) tokens.splice(1, 0, '__static__')
    const id = i === undefined ? `${this.id}-${++this._count}` : i
    this.publish(`${agent.topic}/${tokens.join('/')}`, {
      c: tokens[1] === '__static__' ? tokens[0] : tokens[1],
      f: tokens[2],
      a: args,
      i: id,
      s: this.id,
      v: 4,
      ...more
    })
    const key = JSON.stringify(id)
    const message = await until(
      () => this.on(this.id).find(({ json }) => JSON.stringify(json.i) === key),
      `the answer to ${target}`,
      ms
    )
    return message.json
  }

  /** Like request(), but resolves with the result and rejects with the error */
  async call (agent, target, args, options) {
    const { r, e } = await this.request(agent, target, args, options)
    if (e !== undefined) throw new Error(e.message)
    return r
  }

  /** Resolves with the agent's info once it has that status */
  async agentInfo (agent, status = 'online', ms) {
    const topic = `${agent.topic}/__agentInfo__`
    if (!this.on(topic).length) await this.subscribe(topic)
    const message = await until(
      () => {
        const last = this.on(topic).pop()
        return last && last.json.status === status && last
      },
      `${agent.name} to be ${status}`,
      ms
    ).catch(error => {
      throw new Error(`${error.message}, it said:\n${agent.log}`)
    })
    return message.json
  }

  /** Every status the agent had since somebody asked for its info */
  statuses (agent) {
    return this.on(`${agent.topic}/__agentInfo__`).map(
      ({ json }) => json.status
    )
  }

  /** Resolves with the class info once check() accepts it */
  async classInfo (agent, className, check = () => true, isConcise = true) {
    const level = isConcise ? '__classInfoConcise__' : '__classInfo__'
    const topic = `${agent.topic}/${className}/${level}`
    if (!this.on(topic).length) await this.subscribe(topic)
    const message = await until(() => {
      const last = this.on(topic).pop()
      return last && check(last.json) && last
    }, `the class info of ${className}`)
    return message.json
  }

  /** Resolves when the agent serves */
  async ready (agent, ms) {
    await this.agentInfo(agent, 'online', ms)
  }

  /** Ends as a client does that says goodbye */
  async end () {
    this.publish(`${this.id}/__clientInfo__`, { status: 'offline' })
    await this._client.endAsync()
  }

  /** The network is gone: the broker sends the will */
  drop () {
    this._client.stream.destroy()
  }

  get isOpen () {
    return this._client.connected
  }
}

const mochaHooks = {
  async afterAll () {
    await Promise.all([...running].map(it => (it.end || it.kill).call(it)))
  }
}

module.exports = {
  Agent,
  Broker,
  Connection,
  FakeBroker,
  mochaHooks,
  until,
  wait
}
