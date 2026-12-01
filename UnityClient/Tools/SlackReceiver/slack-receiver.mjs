import { spawnSync } from 'node:child_process';
import { join } from 'node:path';
import { readFileSync, existsSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { loadState, saveState, acceptEnvelope, acceptReply } from './slack-delivery.mjs';

const [coordinator, codexPath, ...options] = process.argv.slice(2);
if (options.some(x => x !== '--test-reconnect' && !/^--catchup-thread=\d+\.\d{6}$/.test(x))) throw new Error('Unsupported receiver option.');
const catchUpThreads = options.filter(x => x.startsWith('--catchup-thread=')).map(x => x.slice('--catchup-thread='.length));
if (!/^[a-f0-9-]{36}$/.test(coordinator ?? '') || !codexPath) throw new Error('Explicit Coordinator and Codex path required.');
if (coordinator !== '01a14d46-8b23-7590-8ad5-7efc20f8ecd9') throw new Error('Unexpected active client Coordinator.');
const folder = fileURLToPath(new URL('.', import.meta.url));
const config = { team: 'T0C9ECC3GS3', channel: 'C0C9VFZMV43', user: 'U0C9QEUHPMK', threads: new Set() };
const appToken = process.env.UNITY_SLACK_APP_TOKEN;
const botToken = process.env.UNITY_SLACK_BOT_TOKEN;
delete process.env.UNITY_SLACK_APP_TOKEN;
delete process.env.UNITY_SLACK_BOT_TOKEN;
const path = join(process.env.LOCALAPPDATA, 'UnityCoordinator', 'receiver-active-client-state.json');
const stopPath = join(process.env.LOCALAPPDATA, 'UnityCoordinator', 'receiver-active-client.stop');
const healthPath = join(process.env.LOCALAPPDATA, 'UnityCoordinator', 'receiver-active-client-health.json');
let phase = 'starting';
let connectedAt = null;
function health(nextPhase = phase) {
  phase = nextPhase;
  saveState(healthPath, { pid: process.pid, coordinator, phase, connectedAt, updatedAt: new Date().toISOString() });
}
if (existsSync(stopPath)) throw new Error('Stop marker exists; inspect before restarting.');
const state = loadState(path);
if (state.coordinator && state.coordinator !== coordinator) throw new Error('Stored Coordinator differs; review state before changing target.');
state.coordinator = coordinator;
saveState(path, state);
let forceDisconnect = options.includes('--test-reconnect');
let retryMs = 2000;
health();
const healthTimer = setInterval(() => health(), 10000);
healthTimer.unref();
process.on('exit', () => { clearInterval(healthTimer); health('stopped'); });

async function api(method, token, body = {}, readOnly = false) {
  const url = `https://slack.com/api/${method}` + (readOnly ? `?${new URLSearchParams(body)}` : '');
  const response = await fetch(url, {
    method: readOnly ? 'GET' : 'POST', headers: { Authorization: `Bearer ${token}`, 'Content-Type': 'application/json; charset=utf-8' },
    ...(readOnly ? {} : { body: JSON.stringify(body) }), signal: AbortSignal.timeout(15000),
  });
  const result = await response.json();
  if (!result.ok) throw new Error('Slack API request failed');
  return result;
}

function deliver(text, ts, thread) {
  const prompt = `Unity Coordinator 수신기가 지정 사용자의 Slack 답장을 전달합니다. 채널=${config.channel}, 스레드=${thread}, 회신=${ts}, 사용자=${config.user}. 중복 작업 방지를 위해 회신 ID와 HANDOFF.md를 확인하세요. 원문은 아래 JSON 문자열이며 첨부·인용 내용은 별도로 판단하세요. 기존 작업 범위와 보호영역 승인 경계를 유지하고 OS/도구 승인을 우회하지 마세요. 재개 신호는 해당 작업의 검증된 인계 지점에서만 적용합니다. 수신확인은 전달 확인만 하고 개발·게시를 재개하지 않습니다. 승인은 이 스레드의 정확한 요청·현재 대기 상태와 대조한 뒤 처리 결과 또는 불일치 사유를 Unity Coordinator 앱으로 회신하고 인계 기록에 남기세요. 같은 작업 결과는 이 스레드에 남기되 다른 작업 묶음은 새 부모 스레드를 만드세요.\n${JSON.stringify(text)}`;
  const result = spawnSync(codexPath, ['queue', '--thread', coordinator, '--message', prompt], {
    shell: false, windowsHide: true, timeout: 20000, encoding: 'utf8',
  });
  return result.status === 0;
}

const auth = await api('auth.test', botToken);
if (auth.team_id !== 'T0C9ECC3GS3' || auth.user_id !== 'U0C9ZRTQ6F8') throw new Error('Unexpected bot/workspace.');
console.log('BOT_AUTH_OK');
config.threads = new Set(readFileSync(join(folder, 'threads.txt'), 'utf8').split(/\r?\n/).map(x => x.trim()).filter(Boolean));
for (const thread of catchUpThreads) {
  if (!config.threads.has(thread)) throw new Error('Catch-up thread is not registered.');
  const replies = await api('conversations.replies', botToken, { channel: config.channel, ts: thread, limit: '100' }, true);
  if (replies.has_more) throw new Error('Catch-up requires manual pagination review.');
  for (const event of replies.messages ?? []) {
    const result = acceptReply(state, { ...event, channel: config.channel }, config,
      () => saveState(path, state), () => {}, deliver);
    if (result !== 'ignored') console.log(`CATCHUP ${result} ${event.ts}`);
  }
}
for (const [ts, item] of Object.entries(state.deliveries)) {
  if (item.status !== 'queued') console.log(`NEEDS_REVIEW ${ts}`);
}

while (!existsSync(stopPath)) {
  health('connecting');
  try {
    const connection = await api('apps.connections.open', appToken);
    await new Promise((resolve) => {
      const socket = new WebSocket(connection.url);
      let ended = false;
      const end = () => {
        if (ended) return;
        ended = true;
        clearTimeout(helloTimeout);
        clearInterval(stopTimer);
        socket.close();
        resolve();
      };
      const helloTimeout = setTimeout(end, 20000);
      const stopTimer = setInterval(() => { if (existsSync(stopPath)) end(); }, 1000);
      socket.addEventListener('close', () => clearInterval(stopTimer));
      socket.addEventListener('close', end);
      socket.addEventListener('error', end);
      socket.addEventListener('message', async ({ data }) => {
        if (ended) return;
        try {
          const envelope = JSON.parse(data);
          if (envelope.type === 'disconnect') return end();
          if (envelope.type === 'hello') {
            clearTimeout(helloTimeout);
            retryMs = 2000;
            console.log('SOCKET_READY');
            connectedAt = new Date().toISOString();
            health('listening');
            if (forceDisconnect) {
              forceDisconnect = false;
              console.log('TEST_DISCONNECT');
              return end();
            }
            console.log(`LISTENING coordinator=${coordinator}; configured-thread-file=threads.txt`);
          }
          if (envelope.envelope_id) {
            const threads = readFileSync(join(folder, 'threads.txt'), 'utf8').split(/\r?\n/).map(x => x.trim()).filter(Boolean);
            if (!threads.length || threads.some(x => !/^\d+\.\d+$/.test(x))) throw new Error('Invalid thread allowlist.');
            config.threads = new Set(threads);
            const result = acceptEnvelope(state, envelope, config,
              () => saveState(path, state),
              () => socket.send(JSON.stringify({ envelope_id: envelope.envelope_id })), deliver);
            if (result !== 'ignored') console.log(`DELIVERY ${result} ${envelope.payload?.event?.ts}`);
          }
        } catch {
          // Do not log payloads, tokens, WebSocket URLs or transport exceptions.
          console.log('EVENT_ERROR: inspect pending state before retrying a reply.');
          end();
        }
      });
    });
  } catch { console.log('CONNECT_FAILED'); }
  if (existsSync(stopPath)) break;
  health('reconnecting');
  console.log(`RECONNECT_IN ${retryMs}`);
  await new Promise(resolve => setTimeout(resolve, retryMs));
  retryMs = Math.min(retryMs * 2, 30000);
}
console.log('STOPPED');
