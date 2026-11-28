// Forward only the game's navigation and quiz events from the Mosaico-owned USB link.
const {execFile, spawn} = require('node:child_process');
const {createInterface} = require('node:readline');
const path = require('node:path');
const {promisify} = require('node:util');

const project = path.resolve(process.env.MOSAICO_PROJECT || path.join(__dirname, '..'));
const launcher = path.resolve(__dirname, '../../../mosaico.py');
const python = process.env.MOSAICO_PYTHON || 'python3';
const run = promisify(execFile);
const gameEvent = /^LE:(?:open:(?:explore|album|passport|voice)|solved:[0-8])$/;

function eventFrom(record, device, since) {
  if (record.kind !== 'log' || record.device_id !== device ||
      !(record.host_receive_wall_ns / 1e6 >= since)) return;
  const parsed = record.parsed;
  if (parsed?.tag === 'explorer' && gameEvent.test(parsed.message)) return parsed.message;
  // Protocol log frames can carry an unparsed ESP-IDF line on some transports.
  const text = (record.text || '').replace(/\x1b\[[\d;]*m/g, '').trim();
  const line = text.match(/^I \(\d+\) explorer: (LE:\S+)$/)?.[1];
  if (line && gameEvent.test(line)) return line;
}

async function streamBoard(res) {
  const abort = new AbortController();
  let monitor;
  res.once('close', () => {
    abort.abort();
    // The CLI handles SIGINT and releases the nested log follower and its USB lease.
    if (monitor && monitor.exitCode === null) monitor.kill('SIGINT');
  });
  const since = Date.now();
  const target = process.env.MOSAICO_DEVICE_ID ? ['--device-id', process.env.MOSAICO_DEVICE_ID] : [];
  function send(message) {
    if (!res.destroyed) res.write(JSON.stringify(message) + '\n');
  }
  try {
    const {stdout} = await run(python, [launcher, 'iris', 'device-status', '--project', project,
      ...target, '--json'], {signal: abort.signal, timeout: 25000, maxBuffer: 256 * 1024});
    const status = JSON.parse(stdout);
    const device = status.device;
    if (!status.ok || !device?.present || device.stale || device.firmware_mode !== 'normal' ||
        device.project_name !== 'lumo-os' || !device.device_id) {
      throw Error('Start Lumo OS on the connected board, then reconnect.');
    }
    res.writeHead(200, {'Content-Type': 'application/x-ndjson', 'Cache-Control': 'no-store'});
    send({status: 'connected'});
    monitor = spawn(python, [launcher, 'iris', 'logs', '--project', project, '--device-id',
      device.device_id, '--grep', 'LE:', '--json'], {stdio: ['ignore', 'pipe', 'ignore']});
    const done = new Promise((resolve, reject) => {
      monitor.once('error', reject);
      monitor.once('close', resolve);
    });
    const records = createInterface({input: monitor.stdout});
    records.on('line', line => {
      let record;
      try { record = JSON.parse(line); } catch { return; }
      const event = eventFrom(record, device.device_id, since);
      if (event) send({event});
    });
    await done;
    send({error: 'Board connection ended. Reconnect to continue.'});
  } catch (error) {
    if (res.destroyed) return;
    if (!res.headersSent) res.writeHead(503, {'Content-Type': 'application/x-ndjson', 'Cache-Control': 'no-store'});
    send({error: error.message.startsWith('Start Lumo OS') ? error.message :
      'Could not connect to Lumo OS. Check the USB cable and the Mosaico Gateway, then reconnect.'});
  } finally {
    if (!res.destroyed) res.end();
  }
}

module.exports = {eventFrom, streamBoard};
