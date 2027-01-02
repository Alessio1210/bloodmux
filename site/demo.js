'use strict';
// A scripted imitation of Bloodmux. Nothing here executes commands or touches the network.
const $ = (s) => document.querySelector(s);
const screen = $('#screen');
const esc = (s) => s.replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c]);
const c = (cls, s) => `<span class="${cls}">${esc(s)}</span>`;
const prompt = (name) => `${c('blue b', name)} ${c('green', '❯')} `;
const reduced = matchMedia('(prefers-reduced-motion: reduce)').matches;

let S;
let run = 0; // bumps on reset or a new step so stale timers stop

const editor = [
  '"""Station names for the departures board."""', '', 'def station(name):', '    return name.strip().upper()', '',
  'def departure(name, minutes):', '    label = station(name)', '    if minutes == 0:', '        return f"{label} · now"',
  '    return f"{label} · {minutes} min"',
].map((l, i) => `${c('dim', String(i + 1).padStart(2) + ' ')}${esc(l)}`).join('\n');

const changes = {
  coder: {
    file: 'board.py',
    diff: [['', 'diff --git a/board.py b/board.py'], ['', '--- a/board.py'], ['', '+++ b/board.py'], ['blue', '@@ -7,6 +7,8 @@ def station(name):'],
      ['', ' def departure(name, minutes):'], ['', '     label = station(name)'], ['green', '+    if minutes < 0:'],
      ['green', '+        return f"{label} · departed"'], ['', '     if minutes == 0:'], ['', '         return f"{label} · now"']],
  },
  tester: {
    file: 'test_board.py',
    diff: [['', 'diff --git a/test_board.py b/test_board.py'], ['', '--- a/test_board.py'], ['', '+++ b/test_board.py'], ['blue', '@@ -11,2 +11,5 @@ class Board(unittest.TestCase):'],
      ['', '     def test_now(self):'], ['', '         self.assertEqual(departure("Oslo", 0), "OSLO · now")'], ['green', '+'],
      ['green', '+    def test_one_minute(self):'], ['green', '+        self.assertEqual(departure("Bern", 1), "BERN · 1 min")']],
  },
};

function reset() {
  run++;
  const shell = [
    prompt('transit') + 'python -B -m unittest -q', 'Ran 3 tests in 0.000s', '', 'OK',
    prompt('transit') + 'git status -sb', '## ' + c('green', 'main'),
  ];
  S = {
    projects: [{ name: 'transit', branch: 'main' }],
    tabs: [{ project: 0, title: 'Bloodmux / transit', shell }],
    project: 0, tab: 0, mode: 'term', leader: false, cmd: '', sel: 0, notice: '', message: '', msg: '',
  };
  document.querySelectorAll('#steps li').forEach((li) => li.classList.remove('done'));
  say('Press a step, or click the terminal and type.');
  render();
}

const say = (t) => { $('#status').textContent = t; };
const done = (i) => document.querySelectorAll('#steps li')[i].classList.add('done');
const project = () => S.projects[S.project];
const projectTabs = () => S.tabs.filter((t) => t.project === S.project);
const current = () => S.tabs[S.tab];
const agents = () => S.tabs.filter((t) => t.agent);

function later(ms, fn) {
  const mine = run;
  setTimeout(() => { if (mine === run) fn(); }, reduced ? 0 : ms);
}

// Same rule as Bloodmux: lowercase ASCII words joined by dashes, about 40 characters.
const slug = (s) => (s.toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-+/, '').slice(0, 40).replace(/-+$/, '') || 'task');

function startTask(agent, text) {
  if (S.projects.length > 6) { S.message = 'The demo stops at six tasks. Reset to start again.'; return; }
  const base = slug(text);
  let name = base;
  for (let n = 2; S.projects.some((p) => p.branch === `task/${name}`); n++) name = `${base}-${n}`;
  const p = { name: `transit@task/${name}`, branch: `task/${name}`, dir: `~/projects/transit-worktrees/task-${name}`, agent, dirty: false };
  S.projects.push(p);
  const tab = { project: S.projects.length - 1, title: agent, agent, status: 'running', shell: [
    c(agent === 'coder' ? 'blue b' : 'pink b', `● ${agent}`) + c('dim', '  scripted stand-in'), '',
    c('dim', p.dir), '## ' + c('green', p.branch), '', 'Task: ' + esc(text),
  ] };
  S.tabs.push(tab);
  S.project = tab.project;
  S.tab = S.tabs.length - 1;
  S.mode = 'term';
  say(`Created ${p.branch} in its own worktree and started ${agent} there.`);
  if (p.branch === 'task/fix-past-trains') done(0);
  if (p.branch === 'task/test-one-minute') done(1);
  later(900, () => work(tab, p));
}

function work(tab, p) {
  const change = changes[tab.agent];
  p.dirty = true;
  tab.shell.push(c('dim', `  edited ${change.file}`));
  if (tab.agent === 'coder') {
    tab.status = 'waiting';
    tab.shell.push('', c('amber b', 'Ready to run the tests? Press Enter.'));
    S.notice = `coder in ${p.name} waiting: Ready to run the tests?`;
  } else {
    finish(tab, 4);
  }
  render();
}

function finish(tab, count) {
  tab.status = 'completed';
  tab.shell.push(c('green', `Ran ${count} tests in 0.000s`), c('green b', 'OK'), c('dim', '[agent exited with code 0]'));
  S.notice = `${tab.agent} in ${S.projects[tab.project].name} completed`;
}

function command(line) {
  const text = line.trim();
  const task = text.match(/^task\s+(.+)$/);
  S.mode = 'term';
  if (task) {
    const named = task[1].match(/^(coder|tester)\s+"([^"]+)"$/);
    const plain = task[1].match(/^"([^"]+)"$/);
    if (named) startTask(named[1], named[2]);
    else if (plain) startTask('coder', plain[1]);
    else S.message = 'Use :task "description" or :task tester "description"';
  } else if (text === 'agents') openView('agents');
  else if (text === 'git') openView('git');
  else if (text) S.message = 'This demo knows :task, :agents and :git';
}

function openView(mode) { S.mode = mode; S.sel = 0; S.message = ''; }

function jump(tab) {
  S.tab = S.tabs.indexOf(tab);
  S.project = tab.project;
  S.mode = 'term';
}

function press(k) {
  if (k === 'leader') { S.leader = !S.leader; render(); return; }
  S.notice = '';
  if (k !== 'shift') S.message = '';
  const up = k === 'up' || (k === 'k' && S.mode !== 'cmd' && S.mode !== 'msg');
  const down = k === 'down' || (k === 'j' && S.mode !== 'cmd' && S.mode !== 'msg');

  if (S.leader) {
    S.leader = false;
    if (k === ':') { S.mode = 'cmd'; S.cmd = ''; }
    else if (k === 'a') openView('agents');
    else if (k === 'g') openView('git');
    else if (k === 'h' || k === 'w') { openView('home'); S.sel = S.project; }
    else if (/^[1-9]$/.test(k) && projectTabs()[k - 1]) jump(projectTabs()[k - 1]);
    else S.message = 'In this demo the leader takes : a g h and tab numbers';
  } else if (S.mode === 'cmd' || S.mode === 'msg') {
    const field = S.mode === 'cmd' ? 'cmd' : 'msg';
    if (k === 'escape') S.mode = field === 'cmd' ? 'term' : 'git';
    else if (k === 'backspace') S[field] = S[field].slice(0, -1);
    else if (k === 'enter') {
      if (field === 'cmd') command(S.cmd);
      else if (S.msg.trim()) S.mode = 'confirm';
    } else if (k.length === 1 && S[field].length < 80) S[field] += k;
  } else if (S.mode === 'term') {
    const tab = current();
    if (k === ':' && !tab.agent) { S.mode = 'cmd'; S.cmd = ''; }
    else if (k === 'enter' && tab.status === 'waiting') {
      tab.status = 'running';
      tab.shell.push(c('dim', 'running tests…'));
      done(2);
      say('The agent got your Enter and carried on.');
      later(700, () => { finish(tab, 3); render(); });
    } else S.message = 'Press Ctrl+b first, or use a step';
  } else if (k === 'q' || k === 'escape') {
    if (S.mode === 'diff') S.mode = 'git';
    else if (S.mode === 'confirm') S.mode = 'git';
    else S.mode = 'term';
  } else if (S.mode === 'home') {
    if (up) S.sel = (S.sel + S.projects.length - 1) % S.projects.length;
    else if (down) S.sel = (S.sel + 1) % S.projects.length;
    else if (k === 'enter') jump(S.tabs.find((t) => t.project === S.sel));
    else if (k === ':') { S.mode = 'cmd'; S.cmd = ''; }
    else if (k === 'a') openView('agents');
    else if (k === 'v') { S.project = S.sel; S.tab = S.tabs.findIndex((t) => t.project === S.sel); openView('git'); }
  } else if (S.mode === 'agents') {
    const list = agents();
    if (up && list.length) S.sel = (S.sel + list.length - 1) % list.length;
    else if (down && list.length) S.sel = (S.sel + 1) % list.length;
    else if (k === 'enter' && list[S.sel]) jump(list[S.sel]);
  } else if (S.mode === 'git') {
    const p = project();
    if (k === 'enter' && p.dirty) { S.mode = 'diff'; done(3); say(`This diff is only what changed on ${p.branch}.`); }
    else if (k === 'C' && p.dirty) { S.mode = 'msg'; S.msg = ''; }
  } else if (S.mode === 'confirm') {
    if (k === 'y') {
      project().dirty = false;
      done(4);
      say(`Committed on ${project().branch}. main has not changed.`);
    }
    S.mode = 'git';
  } else if (S.mode === 'diff' && k === 'C') { S.mode = 'msg'; S.msg = ''; }
  render();
}

function view(title, subtitle, rows, help) {
  return `<pre class="full">${c('b', title)}\n${c('dim', subtitle)}\n\n${rows}</pre><div class="help">${esc(help)}</div>`;
}

const list = (items) => items.map((t, i) => (i === S.sel ? `<span class="sel">${esc(t)}</span>` : esc(t))).join('\n');

function render() {
  const p = project();
  let body;
  document.querySelector('[data-key="leader"]').setAttribute('aria-pressed', S.leader);

  if (S.mode === 'home') {
    const sel = S.projects[S.sel];
    body = view('Bloodmux   Project sessions', 'Each task is listed beside its repository',
      list(S.projects.map((x) => x.name)) + `\n\n${c('b', sel.name)}\n${esc(sel.dir || '~/projects/transit')}\nGit  ${esc(sel.branch)} · ${sel.dirty ? '1 changed' : 'clean'}`,
      '↑↓ select  Enter open  v git  a agents  : commands');
  } else if (S.mode === 'agents') {
    const rows = agents().map((t) => `${t.agent} in ${S.projects[t.project].name} · ${t.status === 'waiting' ? 'waiting: Ready to run the tests?' : t.status}`);
    body = view('Agents', 'waiting means the agent signalled it. Quiet agents show as running.',
      rows.length ? list(rows) : 'No agents yet. Start one with :task.', '↑↓ select  Enter open  q back');
  } else if (S.mode === 'git' || S.mode === 'msg' || S.mode === 'confirm') {
    let rows = p.dirty ? `<span class="sel"> M ${esc(changes[p.agent].file)}</span>` : 'Working tree clean';
    let help = 'Enter diff  C commit all  q back';
    if (S.mode === 'msg') { rows += `\n\nCommit all  ${esc(S.msg)}<span class="cursor"></span>`; help = 'Enter review   Esc cancel'; }
    if (S.mode === 'confirm') { rows += `\n\n${c('amber', `Commit 1 file: ${S.msg}`)}`; help = 'y run Git with hooks and repo settings   any other key cancels'; }
    body = view(`Git · ${p.name}`, `${p.branch} → no upstream · ${p.dirty ? 1 : 0} changed`, rows, help);
  } else if (S.mode === 'diff') {
    const change = changes[p.agent];
    body = view(`Diff · ${change.file}`, 'all changes', change.diff.map(([k, t]) => c(k, t)).join('\n'), 'C commit all  q back');
  } else {
    const tabs = projectTabs().map((t, i) =>
      `<button type="button" tabindex="-1" class="tab${t === current() ? ' on' : ''}" data-tab="${S.tabs.indexOf(t)}">${i + 1} ${t.status === 'waiting' ? '! ' : ''}${esc(t.title)}</button>`).join('');
    const overlay = S.mode === 'cmd'
      ? `<div class="command-line"><b>:</b><span>${esc(S.cmd)}</span><span class="cursor"></span></div>`
      : S.notice ? `<span class="notice">${esc(S.notice)}</span>` : '';
    const tab = current();
    const lines = tab.shell.map((l) => `<span>${l || ' '}</span>`).join('');
    const end = tab.agent ? '' : `<span>${prompt('transit')}<span class="cursor"></span></span>`;
    const panes = tab.agent
      ? `<div class="panes one"><pre class="pane">${lines}</pre></div>`
      : `<div class="panes"><pre class="pane editor">${editor}</pre><pre class="pane">${lines}${end}</pre></div>`;
    body = `<div class="bar">${tabs}${overlay}</div>${panes}`;
  }
  if (S.message) body += `<div class="help amber">${esc(S.message)}</div>`;
  else if (S.leader) body += '<div class="help blue">Ctrl+b … now press : a g or h</div>';
  screen.innerHTML = body;
  const shell = screen.querySelector('.pane:not(.editor)');
  if (shell) shell.scrollTop = shell.scrollHeight;
}

// Guided steps: each one first brings the session to where that step starts.
function step(i) {
  run++;
  S.leader = false;
  S.mode = 'term';
  settle();
  const task = (agent, text) => {
    const from = S.tabs[0];
    jump(from);
    S.mode = 'cmd';
    S.cmd = '';
    const line = `task ${agent} "${text}"`;
    let n = 0;
    const type = () => {
      S.cmd = line.slice(0, ++n);
      render();
      if (n < line.length) later(28, type);
      else later(350, () => press('enter'));
    };
    if (reduced) { command(line); render(); } else type();
  };
  const ensure = (agent, text) => {
    if (!S.projects.some((p) => p.branch === `task/${slug(text)}`)) { startTask(agent, text); run++; settle(); }
    return S.tabs.find((t) => t.project && S.projects[t.project].branch === `task/${slug(text)}`);
  };

  if (i === 0) task('coder', 'Fix past trains');
  else if (i === 1) task('tester', 'Test one minute');
  else {
    const tab = ensure('coder', 'Fix past trains');
    jump(tab);
    if (i === 2) {
      if (tab.status !== 'waiting') { say('That agent already has its answer. Reset to see it wait again.'); render(); return; }
      openView('agents');
      S.sel = agents().indexOf(tab);
      render();
      later(1100, () => { jump(tab); render(); later(900, () => press('enter')); });
    } else {
      if (!S.projects[tab.project].dirty) { say('The fix is already committed. Reset to run it again.'); render(); return; }
      openView('git');
      render();
      if (i === 3) later(800, () => press('enter'));
      else later(700, () => {
        S.mode = 'msg';
        S.msg = 'Show departed trains';
        render();
        later(900, () => { press('enter'); later(1100, () => press('y')); });
      });
    }
  }
}

// Finish any agent work whose timer a new step cancelled.
function settle() {
  for (const t of agents()) {
    const p = S.projects[t.project];
    if (t.status !== 'running') continue;
    if (!p.dirty && t.shell.length === 6) work(t, p);
    else if (t.agent === 'coder') finish(t, 3);
  }
}

const names = { Enter: 'enter', Escape: 'escape', Backspace: 'backspace', ArrowUp: 'up', ArrowDown: 'down' };
screen.addEventListener('keydown', (e) => {
  if (e.ctrlKey && e.key.toLowerCase() === 'b') { e.preventDefault(); press('leader'); return; }
  if (e.ctrlKey || e.metaKey || e.altKey) return;
  const key = names[e.key] || (e.key.length === 1 ? e.key : null);
  if (!key) return;
  e.preventDefault();
  run++; // typing takes over from a running step
  settle();
  press(key);
});
screen.addEventListener('click', (e) => {
  const tab = e.target.closest('[data-tab]');
  if (tab) { jump(S.tabs[tab.dataset.tab]); render(); }
  screen.focus({ preventScroll: true });
});
document.querySelectorAll('.keys button').forEach((b) => b.addEventListener('click', () => { run++; settle(); press(b.dataset.key); }));
document.querySelectorAll('[data-step]').forEach((b) => b.addEventListener('click', () => {
  step(Number(b.dataset.step));
  if (matchMedia('(max-width: 960px)').matches) screen.scrollIntoView({ block: 'center' });
}));
$('#reset').addEventListener('click', reset);

$('#copy').addEventListener('click', async () => {
  try {
    await navigator.clipboard.writeText($('#cmd').textContent);
    $('#copy').textContent = 'Copied';
  } catch {
    getSelection().selectAllChildren($('#cmd'));
    $('#copy').textContent = 'Selected, press Ctrl+C';
  }
});
$('#play').addEventListener('click', () => {
  const on = $('#play').getAttribute('aria-pressed') !== 'true';
  $('#play').setAttribute('aria-pressed', on);
  $('#play').textContent = on ? 'Stop the recording' : 'Play the 10-second recording';
  $('#recording').src = on ? 'worktrees.gif' : 'worktrees.png';
});

reset();
