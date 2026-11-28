const connectButton = document.getElementById('connect');
const gatewayButton = document.getElementById('gateway');
const connectionStatus = document.getElementById('connection');
let gatewayConnection;
let serialReader;

async function boardEvent(line) {
  // Connecting before the journal iframe finishes loading must still record the answer.
  if (!game.contentWindow.award) await new Promise(resolve => game.addEventListener('load', resolve, {once: true}));
  const match = /^LE:open:(explore|album|passport|voice)$/.exec(line);
  if (match) return route(match[1]);
  const solved = /^LE:solved:([0-8])$/.exec(line);
  if (solved) {
    const question = Number(solved[1]);
    const subject = Math.floor(question / 3);
    game.contentWindow.award(subject, 10, 'quiz' + subject + '-' + question % 3);
    if (active === 'passport') game.contentWindow.render();
  }
}

async function readLines(reader, onLine) {
  const decoder = new TextDecoder();
  let pending = '';
  for (;;) {
    const {value, done} = await reader.read();
    if (done) break;
    const lines = (pending + decoder.decode(value, {stream: true})).split('\n');
    pending = lines.pop().slice(-1024);
    for (const line of lines) if (line.trim()) await onLine(line.trim());
  }
}

function resetButtons() {
  gatewayButton.disabled = false;
  gatewayButton.textContent = 'Connect Lumo OS';
  connectButton.disabled = !navigator.serial;
  connectButton.textContent = 'Standalone USB';
}
resetButtons();

gatewayButton.onclick = async () => {
  if (gatewayConnection) return gatewayConnection.abort();
  const connection = new AbortController();
  gatewayConnection = connection;
  connectButton.disabled = true;
  gatewayButton.textContent = 'Disconnect';
  connectionStatus.textContent = 'Connecting to Lumo OS…';
  let reader;
  try {
    const response = await fetch('/board/events', {method: 'POST', signal: connection.signal});
    reader = response.body.getReader();
    await readLines(reader, async line => {
      const record = JSON.parse(line);
      if (record.error) throw Error(record.error);
      if (record.status === 'connected') connectionStatus.textContent = 'Lumo OS connected · Tap the board to play';
      if (record.event) await boardEvent(record.event);
    });
    connectionStatus.textContent = 'Board disconnected';
  } catch (error) {
    connectionStatus.textContent = connection.signal.aborted ? 'Board disconnected' : error.message;
  } finally {
    connection.abort();
    reader?.releaseLock();
    gatewayConnection = undefined;
    resetButtons();
  }
};

connectButton.onclick = async () => {
  if (serialReader) return serialReader.cancel().catch(() => {});
  gatewayButton.disabled = true;
  connectButton.disabled = true;
  let port;
  try {
    port = await navigator.serial.requestPort();
    await port.open({baudRate: 115200});
    await port.setSignals({dataTerminalReady: true});
    serialReader = port.readable.getReader();
    connectButton.textContent = 'Disconnect';
    connectButton.disabled = false;
    connectionStatus.textContent = 'Standalone USB connected · Tap the board to play';
    await readLines(serialReader, boardEvent);
    connectionStatus.textContent = 'Board disconnected';
  } catch (error) {
    connectionStatus.textContent = error.name === 'NotFoundError' ? 'Board disconnected' : 'USB connection closed · ' + error.message;
  } finally {
    serialReader?.releaseLock();
    serialReader = undefined;
    if (port) await port.close().catch(() => {});
    resetButtons();
  }
};
