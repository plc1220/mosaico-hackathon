const list = document.querySelector('#apps');
const empty = document.querySelector('#empty');
const statusLine = document.querySelector('#status');
const form = document.querySelector('#publish');
const input = document.querySelector('#file');
const submit = document.querySelector('#submit');

function textNode(tag, value) {
  const node = document.createElement(tag);
  node.textContent = value;
  return node;
}

async function loadCatalog() {
  const response = await fetch('/api/apps');
  const data = await response.json();
  if (!response.ok) throw new Error(data.error || 'Could not read the catalog.');
  list.replaceChildren();
  for (const app of data) {
    const row = document.createElement('li');
    const detail = document.createElement('div');
    detail.append(textNode('h3', app.title), textNode('p', app.description), textNode('small', `${app.author} · v${app.version}`));
    const link = textNode('a', 'Download JSON');
    link.href = `/packages/${encodeURIComponent(app.id)}.json`;
    link.setAttribute('aria-label', `Download ${app.title} JSON`);
    row.append(detail, link);
    list.append(row);
  }
  empty.textContent = data.length ? '' : 'Publish the first app to start this catalog.';
  empty.hidden = data.length > 0;
}

form.addEventListener('submit', async event => {
  event.preventDefault();
  const file = input.files[0];
  if (!file) return;
  if (file.size > 65536) {
    statusLine.textContent = 'Choose a package of up to 64 KiB.';
    return;
  }
  input.disabled = submit.disabled = true;
  statusLine.textContent = 'Checking package…';
  try {
    const response = await fetch('/api/apps', {method: 'POST', headers: {'Content-Type': 'application/json'}, body: file});
    const result = await response.json();
    if (!response.ok) throw new Error(result.error || 'The app could not be published.');
    statusLine.textContent = result.message;
    input.value = '';
    await loadCatalog();
  } catch (error) {
    statusLine.textContent = error.message;
  } finally {
    input.disabled = submit.disabled = false;
  }
});

loadCatalog().catch(error => { empty.textContent = error.message; });
