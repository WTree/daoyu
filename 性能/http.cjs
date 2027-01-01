const net = require('node:net');
const { spawn } = require('node:child_process');
const assert = require('node:assert/strict');
const { once } = require('node:events');
const { performance } = require('node:perf_hooks');
const path = require('node:path');

const root = path.resolve(__dirname, '..');
const servers = [];

function start(command, args, cwd) {
  const server = spawn(command, args, { cwd, stdio: ['ignore', 'pipe', 'pipe'] });
  servers.push(server);
  return new Promise((resolve, reject) => {
    let logs = '';
    const timer = setTimeout(() => reject(new Error('启动超时：' + logs)), 15000);
    const parse = chunk => {
      logs += chunk;
      const match = logs.match(/127\.0\.0\.1:(\d+)/);
      if (match) {
        clearTimeout(timer);
        resolve(Number(match[1]));
      }
    };
    server.stdout.on('data', parse);
    server.stderr.on('data', parse);
    server.once('error', error => {
      clearTimeout(timer);
      reject(error);
    });
    server.once('exit', code => {
      clearTimeout(timer);
      reject(new Error('服务退出：' + code + ' ' + logs));
    });
  });
}

async function check(port, route) {
  const response = await fetch('http://127.0.0.1:' + port + route);
  assert.equal(response.headers.get('content-type'), 'application/json');
  const body = await response.text();
  JSON.parse(body);
  return [response.status, body];
}

// Each connection has at most one request in flight. Count only complete,
// byte-for-byte matching responses, even when TCP splits a response.
function sendRequests(socket, request, expected, startTime, duration, latencies) {
  return new Promise((resolve, reject) => {
    let pending = Buffer.alloc(0);
    let sent;
    function send() {
      sent = performance.now();
      socket.write(request);
    }
    socket.setTimeout(3000, () => reject(new Error('请求超时')));
    socket.on('error', reject);
    socket.on('end', () => reject(new Error('连接提前关闭')));
    socket.on('data', data => {
      const now = performance.now();
      pending = pending.length ? Buffer.concat([pending, data]) : data;
      const end = pending.indexOf('\r\n\r\n');
      if (end < 0 || pending.length < end + 4 + expected.length) return;
      if (pending.toString('ascii', 0, 12) !== 'HTTP/1.1 200' ||
          !pending.subarray(end + 4).equals(expected)) {
        reject(new Error('响应不一致：' + pending.toString()));
        return;
      }
      latencies.push(now - sent);
      pending = Buffer.alloc(0);
      if (now - startTime >= duration) resolve();
      else send();
    });
    send();
  });
}

async function measure(port, route, body, concurrency, duration) {
  const sockets = Array.from({ length: concurrency }, () =>
    net.connect(port, '127.0.0.1').setNoDelay(true));
  const request = Buffer.from(
    'GET ' + route + ' HTTP/1.1\r\nHost: 127.0.0.1:' + port + '\r\nConnection: keep-alive\r\n\r\n');
  const expected = Buffer.from(body);
  const latencies = [];
  try {
    await Promise.all(sockets.map(socket => once(socket, 'connect')));
    const startTime = performance.now();
    await Promise.all(sockets.map(socket =>
      sendRequests(socket, request, expected, startTime, duration, latencies)));
    const elapsed = performance.now() - startTime;
    latencies.sort((a, b) => a - b);
    return {
      rps: latencies.length * 1000 / elapsed,
      p50: latencies[Math.floor(latencies.length * 0.50)],
      p99: latencies[Math.floor(latencies.length * 0.99)]
    };
  } finally {
    sockets.forEach(socket => socket.destroy());
  }
}

function median(rounds, metric) {
  const values = rounds.map(round => round[metric]).sort((a, b) => a - b);
  return values[Math.floor(values.length / 2)];
}

async function main() {
  const ports = [
    await start('./build-perf/daoyu', ['demo/http_api.法', '0'], root),
    await start('./.venv/bin/python', [
      '-B', '-m', 'uvicorn', 'fastapi_app:app', '--host', '127.0.0.1', '--port', '0',
      '--workers', '1', '--no-access-log', '--loop', 'uvloop', '--http', 'httptools'
    ], __dirname)
  ];
  const bodies = {};
  for (const [route, status] of Object.entries({
    '/items/2': 200, '/items': 200, '/health': 200,
    '/items/0': 422, '/items/abc': 422, '/items/99': 404
  })) {
    const [dao, python] = await Promise.all(ports.map(port => check(port, route)));
    assert.deepEqual(dao, python, route);
    assert.equal(dao[0], status, route);
    bodies[route] = dao[1];
    console.log('已验证', route, status, dao[1]);
  }

  for (const route of ['/items/2', '/health']) {
    for (const concurrency of [1, 32]) {
      const results = [[], []];
      for (let round = 0; round <= 5; ++round) {
        for (const index of (round % 2 ? [1, 0] : [0, 1])) {
          const result = await measure(ports[index], route, bodies[route], concurrency,
                                       round === 0 ? 500 : 1200);
          if (round !== 0) results[index].push(result);
        }
      }
      for (const [index, rounds] of results.entries()) {
        console.log(route, concurrency, index ? 'FastAPI' : 'Daoyu',
          'RPS', median(rounds, 'rps').toFixed(0),
          'P50(ms)', median(rounds, 'p50').toFixed(3),
          'P99(ms)', median(rounds, 'p99').toFixed(3),
          '每轮 RPS', rounds.map(round => Math.round(round.rps)).join(', '));
      }
    }
  }
}

main().catch(error => {
  console.error(error);
  process.exitCode = 1;
}).finally(() => servers.forEach(server => server.kill('SIGTERM')));
