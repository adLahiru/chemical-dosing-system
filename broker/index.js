'use strict';

const { Aedes } = require('aedes');
const net        = require('net');
const http       = require('http');
const { WebSocketServer, createWebSocketStream } = require('ws');

async function main() {
  // ── Create aedes broker ───────────────────────────────────────────────────
  const aedes = await Aedes.createBroker();

  // ── TCP broker on port 1884 ───────────────────────────────────────────────
  // Listen on 0.0.0.0 so both Wokwi (via net.forward) and Node-RED
  // (127.0.0.1) can connect.  Wokwi tunnels ESP32 WiFi traffic through the
  // host-machine loopback via the [[net.forward]] entry in each wokwi.toml.
  const tcpServer = net.createServer(aedes.handle);
  tcpServer.listen(1884, '0.0.0.0', () => {
    console.log('[BROKER] MQTT TCP  listening on 0.0.0.0:1884');
    console.log('[BROKER]   → Node-RED connects to 127.0.0.1:1884');
    console.log('[BROKER]   → Wokwi ESP32s connect via net.forward localhost:1884');
  });

  // ── WebSocket broker on port 9001 ─────────────────────────────────────────
  const httpServer = http.createServer();
  const wsServer   = new WebSocketServer({ server: httpServer });

  wsServer.on('connection', (socket) => {
    const duplex = createWebSocketStream(socket, { binary: true });
    aedes.handle(duplex);
  });

  httpServer.listen(9001, '127.0.0.1', () => {
    console.log('[BROKER] MQTT WS   listening on 127.0.0.1:9001 (browser tooling)');
  });

  // ── Client connection events ──────────────────────────────────────────────
  aedes.on('client', (client) => {
    console.log(`[BROKER] ✓ connected    : ${client.id}`);
  });

  aedes.on('clientDisconnect', (client) => {
    console.log(`[BROKER] ✗ disconnected : ${client.id}`);
  });

  aedes.on('clientError', (client, err) => {
    console.log(`[BROKER] ! client error : ${client ? client.id : 'unknown'} — ${err.message}`);
  });

  aedes.on('connectionError', (client, err) => {
    console.log(`[BROKER] ! conn error   : ${err.message}`);
  });

  // ── Subscription events ───────────────────────────────────────────────────
  aedes.on('subscribe', (subscriptions, client) => {
    subscriptions.forEach(s => {
      console.log(`[BROKER]   sub  ${client.id} → ${s.topic}`);
    });
  });

  aedes.on('unsubscribe', (subscriptions, client) => {
    subscriptions.forEach(s => {
      console.log(`[BROKER]   unsub ${client.id} ← ${s}`);
    });
  });

  // ── Publish events (key topics only — avoids log spam) ───────────────────
  aedes.on('publish', (packet, client) => {
    if (!client) return;  // skip broker-internal retained messages on startup
    const t = packet.topic;
    // Only log status/valve/alarm topics (not high-frequency sensor readings)
    if (t.endsWith('/status') || t.endsWith('/valve') || t === 'chem/system/alarms'
        || t === 'chem/system/state') {
      console.log(`[BROKER]   pub  ${client.id} → ${t} : ${packet.payload.toString().slice(0, 60)}`);
    }
  });

  aedes.on('error', (err) => {
    console.error('[BROKER] Error:', err.message);
  });
}

console.log('[BROKER] Chemical Dosing MQTT Broker starting...');
main().catch(err => {
  console.error('[BROKER] Fatal startup error:', err.message);
  process.exit(1);
});
