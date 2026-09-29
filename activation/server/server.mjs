// The activation server: turns a purchase code into a signed licence file,
// once per computer. The plug-ins call it one time; after that they never
// contact anything again. See ACTIVATION.md for running it.
//
//   POST /v1/activate  { product, code, computer?, version? }
//        200 { licence }            a licence file for the plug-in to keep
//        4xx { error }              a sentence to show the buyer
//   POST /v1/codes     { product, email?, name?, order? }   (Authorization: Bearer <ACTIVATION_ADMIN_TOKEN>)
//        200 { code }               a new code for an order (the same one again for the same order)
//   GET  /health
//
// Settings (environment):
//   PORT                    default 8787 (put HTTPS in front: ACTIVATION.md)
//   ACTIVATION_DATA         the data folder (signing key and codes), default ./data
//   ACTIVATION_ADMIN_TOKEN  enables POST /v1/codes for your shop
//   ACTIVATION_MAX          activations per code, default 5
//   ACTIVATION_RATE         activation attempts per minute from one address, default 10
//   ACTIVATION_SUPPORT      how buyers reach you, e.g. "support@example.com"
//   ACTIVATION_TRUST_PROXY  1 when behind a reverse proxy (client address from X-Forwarded-For)
import { createServer } from 'node:http';
import { timingSafeEqual } from 'node:crypto';
import { addCode, dataDir, loadStore, makeLicence, normaliseCode, productOfCode, products, saveStore, signingKey } from './lib.mjs';

const port = Number(process.env.PORT ?? 8787);
const maxActivations = Number(process.env.ACTIVATION_MAX ?? 5);
const support = process.env.ACTIVATION_SUPPORT ?? 'support';
const adminToken = process.env.ACTIVATION_ADMIN_TOKEN ?? '';
const trustProxy = process.env.ACTIVATION_TRUST_PROXY === '1';
const perMinute = Number(process.env.ACTIVATION_RATE ?? 10);
const key = signingKey(); // Fails at start without a key.

// A few attempts per minute per address: plenty for a person, useless for guessing.
const attempts = new Map();
function limited(address) {
    const now = Date.now();
    const recent = (attempts.get(address) ?? []).filter(t => now - t < 60_000);
    recent.push(now);
    attempts.set(address, recent);
    if (attempts.size > 10_000) for (const [a, times] of attempts) if (now - times.at(-1) > 60_000) attempts.delete(a);
    return recent.length > perMinute;
}

function reply(response, status, body) {
    // With its length (not chunked): the simplest reply for any HTTP client.
    const text = Buffer.from(JSON.stringify(body), 'utf8');
    response.writeHead(status, {
        'Content-Type': 'application/json; charset=utf-8',
        'Content-Length': text.length,
        'Cache-Control': 'no-store',
    });
    response.end(text);
}

async function readJson(request) {
    let text = '';
    for await (const chunk of request) {
        text += chunk;
        if (text.length > 16_384) throw new Error('too large');
    }
    return JSON.parse(text);
}

function activate(body) {
    const product = String(body.product ?? '').toLowerCase();
    if (!products[product]) return [400, { error: 'This version of the plug-in is not recognised.' }];
    const name = products[product].name;
    const code = normaliseCode(body.code, product);
    if (!code) return [400, { error: 'That does not look like an activation code. Copy it from your purchase email.' }];
    const store = loadStore();
    const record = store.codes[code];
    if (!record) return [404, { error: 'That activation code was not found. Check it against your purchase email.' }];
    if (record.product !== product) {
        const other = products[productOfCode(code) ?? record.product].name;
        return [400, { error: `That code is for ${other}, not ${name}.` }];
    }
    if (record.revoked) return [403, { error: `That activation code is no longer valid. Contact ${support}.` }];
    if (record.activations.length >= maxActivations)
        return [403, { error: `That code has been activated ${record.activations.length} times, the most allowed. Contact ${support} to reset it.` }];
    record.activations.push({
        at: new Date().toISOString(),
        computer: String(body.computer ?? '').slice(0, 100),
        version: String(body.version ?? '').slice(0, 20),
    });
    saveStore(store);
    return [200, { licence: makeLicence(code, record, key) }];
}

function createCode(request, body) {
    const given = Buffer.from(String(request.headers.authorization ?? '').replace(/^Bearer /, ''));
    const expected = Buffer.from(adminToken);
    if (!adminToken || given.length !== expected.length || !timingSafeEqual(given, expected))
        return [401, { error: 'Not authorised' }];
    const product = String(body.product ?? '').toLowerCase();
    if (!products[product]) return [400, { error: `product must be one of: ${Object.keys(products).join(', ')}` }];
    const store = loadStore();
    const order = String(body.order ?? '');
    // A shop's webhook may retry: the same order gets the same code.
    if (order) {
        const existing = Object.entries(store.codes).find(([, r]) => r.order === order && r.product === product);
        if (existing) return [200, { code: existing[0] }];
    }
    const code = addCode(store, product, { email: String(body.email ?? ''), name: String(body.name ?? ''), order });
    saveStore(store);
    return [200, { code }];
}

const server = createServer(async (request, response) => {
    try {
        const url = new URL(request.url, 'http://localhost');
        if (request.method === 'GET' && url.pathname === '/health') return reply(response, 200, { ok: true });
        if (request.method !== 'POST' || !['/v1/activate', '/v1/codes'].includes(url.pathname))
            return reply(response, 404, { error: 'Not found' });
        const address = (trustProxy && String(request.headers['x-forwarded-for'] ?? '').split(',')[0].trim())
            || request.socket.remoteAddress;
        if (url.pathname === '/v1/activate' && limited(address))
            return reply(response, 429, { error: 'Too many attempts. Wait a minute and try again.' });
        let body;
        try { body = await readJson(request); } catch { return reply(response, 400, { error: 'Bad request' }); }
        const [status, answer] = url.pathname === '/v1/activate' ? activate(body) : createCode(request, body);
        reply(response, status, answer);
    } catch (error) {
        console.error(error);
        reply(response, 500, { error: `The activation server had a problem. Try again later, or contact ${support}.` });
    }
});

server.listen(port, () => console.log(`Activation server on port ${port} (data: ${dataDir})`));
