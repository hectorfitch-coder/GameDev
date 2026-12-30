import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const PORT = Number(process.env.VDS_PORT || 8787);
const HOST = '127.0.0.1';

// Mirrors EpicGames/PixelStreamingInfrastructure emitUIInteraction JSON contract
// while keeping game simulation completely independent of delivery transport.
const ALLOWED_COMMANDS = new Set([
  'scenario.load',
  'scenario.reset',
  'scenario.setWeather',
  'vehicle.select',
  'camera.setMode',
  'replay.setSlowMo',
  'replay.scrub',
  'replay.togglePause',
]);

const COMMON_SECURITY_HEADERS = {
  'Cross-Origin-Opener-Policy': 'same-origin',
  'Cross-Origin-Embedder-Policy': 'require-corp',
  'Cache-Control': 'no-store',
};

const sessionState = {
  transport: 'ue59-wasm-webgpu-primary',
  emsdkVersion: '6.0.10',
  activeScenario: 'Straightaway (25 Vehicles)',
  weather: 'Clear',
  cameraMode: 'ThirdPerson',
  timeDilation: 1.0,
  paused: false,
  lastCommand: null,
  commandCount: 0,
};

function readBody(req) {
  return new Promise((resolve, reject) => {
    let raw = '';
    req.on('data', (chunk) => {
      raw += chunk;
      if (raw.length > 65536) {
        reject(new Error('Payload too large'));
      }
    });
    req.on('end', () => resolve(raw));
    req.on('error', reject);
  });
}

function sendJson(res, status, data) {
  const body = JSON.stringify(data, null, 2);
  res.writeHead(status, {
    'Content-Type': 'application/json; charset=utf-8',
    ...COMMON_SECURITY_HEADERS,
  });
  res.end(body);
}

const server = http.createServer(async (req, res) => {
  const url = new URL(req.url || '/', `http://${HOST}:${PORT}`);

  if (req.method === 'GET' && url.pathname === '/') {
    const html = fs.readFileSync(path.join(__dirname, 'index.html'), 'utf8');
    res.writeHead(200, {
      'Content-Type': 'text/html; charset=utf-8',
      ...COMMON_SECURITY_HEADERS,
    });
    res.end(html);
    return;
  }

  if (req.method === 'GET' && url.pathname === '/api/wasm-readiness') {
    sendJson(res, 200, {
      ok: true,
      target: 'UE 5.9 WebAssembly + WebGPU (Primary)',
      emsdkVersion: '6.0.10',
      requiredHeaders: {
        'Cross-Origin-Opener-Policy': 'same-origin',
        'Cross-Origin-Embedder-Policy': 'require-corp',
      },
      requiredBrowserFeatures: [
        'crossOriginIsolated (SharedArrayBuffer for multi-threaded Chaos Physics)',
        'WebGPU adapter (navigator.gpu)',
        'WebAssembly SIMD 128-bit (-msimd128)',
        'Gamepad API & Pointer Lock',
      ],
      rendererTier: 'UE 5.9 Mobile/WebGPU (no Nanite, VSM, or Hardware RT)',
      hostingOptions: ['Cloudflare Pages (_headers included)', 'Netlify (_headers included)'],
    });
    return;
  }

  if (req.method === 'GET' && url.pathname === '/api/health') {
    sendJson(res, 200, {
      ok: true,
      service: 'vds-browser-feasibility-probe',
      node: process.version,
      arch: process.arch,
      timestamp: new Date().toISOString(),
    });
    return;
  }

  if (req.method === 'GET' && url.pathname === '/api/protocol') {
    sendJson(res, 200, {
      ok: true,
      schema: 'vds.ui-interaction/v1',
      allowedCommands: [...ALLOWED_COMMANDS],
      state: sessionState,
    });
    return;
  }

  if (req.method === 'POST' && url.pathname === '/api/protocol') {
    try {
      const raw = await readBody(req);
      const envelope = JSON.parse(raw || '{}');
      if (!envelope.command || !ALLOWED_COMMANDS.has(envelope.command)) {
        sendJson(res, 400, {
          ok: false,
          error: 'Unsupported or missing command',
          allowedCommands: [...ALLOWED_COMMANDS],
        });
        return;
      }

      sessionState.commandCount += 1;
      sessionState.lastCommand = {
        command: envelope.command,
        payload: envelope.payload ?? {},
        receivedAt: new Date().toISOString(),
      };

      if (envelope.command === 'camera.setMode' && envelope.payload?.mode) {
        sessionState.cameraMode = String(envelope.payload.mode);
      } else if (envelope.command === 'replay.setSlowMo' && typeof envelope.payload?.scale === 'number') {
        sessionState.timeDilation = Math.min(2.0, Math.max(0.05, envelope.payload.scale));
      } else if (envelope.command === 'replay.togglePause') {
        sessionState.paused = !sessionState.paused;
      } else if (envelope.command === 'scenario.setWeather' && envelope.payload?.weather) {
        sessionState.weather = String(envelope.payload.weather);
      } else if (envelope.command === 'scenario.reset') {
        sessionState.paused = false;
        sessionState.timeDilation = 1.0;
      }

      sendJson(res, 200, {
        ok: true,
        pixelStreamingEnvelope: {
          type: 'uiInteraction',
          descriptor: envelope,
        },
        state: sessionState,
      });
    } catch (err) {
      sendJson(res, 400, { ok: false, error: err instanceof Error ? err.message : 'Bad JSON' });
    }
    return;
  }

  if (req.method === 'POST' && url.pathname === '/api/webrtc/sdp-echo') {
    try {
      const raw = await readBody(req);
      const body = JSON.parse(raw || '{}');
      sendJson(res, 200, {
        ok: true,
        note: 'Signalling loopback echo verified; real SDP answer is supplied by UE 5.9 PixelStreaming2 on x64 GPU host.',
        receivedType: body.type || 'unknown',
        sdpBytes: typeof body.sdp === 'string' ? body.sdp.length : 0,
      });
    } catch (err) {
      sendJson(res, 400, { ok: false, error: err instanceof Error ? err.message : 'Bad SDP payload' });
    }
    return;
  }

  sendJson(res, 404, { ok: false, error: 'Not found' });
});

server.listen(PORT, HOST, () => {
  console.log(`VDS browser feasibility probe listening on http://${HOST}:${PORT}`);
});
