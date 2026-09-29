// The activation server end to end: node --test test.mjs (or npm test).
// Everything happens in a temporary folder; the real data and config.json
// are never touched.
import { test, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { spawn, execFileSync } from 'node:child_process';
import { mkdtempSync, rmSync, writeFileSync, readFileSync } from 'node:fs';
import { createServer } from 'node:net';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const scratch = mkdtempSync(path.join(tmpdir(), 'activation-test-'));
const env = {
    ...process.env,
    ACTIVATION_DATA: path.join(scratch, 'data'),
    ACTIVATION_CLIENT_CONFIG: path.join(scratch, 'config.json'),
    ACTIVATION_ADMIN_TOKEN: 'shop-secret',
    ACTIVATION_SUPPORT: 'help@example.com',
    ACTIVATION_MAX: '3',
    ACTIVATION_RATE: '1000',
};
const servers = [];

const admin = (...args) => execFileSync(process.execPath, [path.join(here, 'admin.mjs'), ...args], { env, encoding: 'utf8' });

function freePort() {
    return new Promise(resolve => {
        const probe = createServer().listen(0, () => {
            const { port } = probe.address();
            probe.close(() => resolve(port));
        });
    });
}

async function startServer(extra = {}) {
    const port = await freePort();
    const child = spawn(process.execPath, [path.join(here, 'server.mjs')], { env: { ...env, ...extra, PORT: String(port) } });
    servers.push(child);
    await new Promise((resolve, reject) => {
        child.stdout.on('data', data => String(data).includes('Activation server') && resolve());
        child.on('exit', code => reject(new Error(`server exited (${code})`)));
    });
    return `http://127.0.0.1:${port}`;
}

async function post(url, body, headers = {}) {
    const response = await fetch(url, { method: 'POST', body: JSON.stringify(body), headers });
    return { status: response.status, body: await response.json() };
}

let checkLicence, server, publicKey;

before(async () => {
    writeFileSync(env.ACTIVATION_CLIENT_CONFIG, JSON.stringify({ activationUrl: '', purchaseUrls: {}, publicKeys: [] }));
    admin('keygen');
    publicKey = JSON.parse(readFileSync(env.ACTIVATION_CLIENT_CONFIG, 'utf8')).publicKeys[0];
    process.env.ACTIVATION_DATA = env.ACTIVATION_DATA;
    ({ checkLicence } = await import('./lib.mjs'));
    server = await startServer();
});

after(() => {
    for (const child of servers) child.kill();
    rmSync(scratch, { recursive: true, force: true });
});

test('keygen writes the public key for the build, once', () => {
    assert.match(publicKey, /^[0-9a-f]{64}$/);
    assert.equal(admin('pubkey').trim(), publicKey);
    assert.throws(() => admin('keygen'), 'a second keygen is refused');
});

test('a code activates once into a signed licence for its product', async () => {
    const code = admin('create', 'lyricvst', '--email', 'jane@example.com', '--name', 'Jane Doe').trim();
    assert.match(code, /^LYRC(-[0-9A-HJKMNP-TV-Z]{5}){4}$/);
    const { status, body } = await post(`${server}/v1/activate`, { product: 'lyricvst', code, computer: 'Studio Mac', version: '2.0.0' });
    assert.equal(status, 200);
    const details = checkLicence(body.licence, [publicKey]);
    assert.equal(details.product, 'lyricvst');
    assert.equal(details.licensee, 'Jane Doe');
    assert.equal(details.email, 'jane@example.com');
    assert.equal(details.v, 1);
    assert.equal(details.expires, undefined, 'licences never expire');

    // Forgiving typing; and the same code always gives the same licence.
    const messy = code.toLowerCase().replace(/-/g, ' ').replace(/0/g, 'o').replace(/1/g, 'l');
    const again = await post(`${server}/v1/activate`, { product: 'lyricvst', code: messy });
    assert.equal(again.status, 200);
    assert.deepEqual(again.body.licence, body.licence);
    assert.match(admin('show', code), /Studio Mac/);
});

test('a tampered licence or another key does not verify', async () => {
    const code = admin('create', 'audiolab').trim();
    const { body } = await post(`${server}/v1/activate`, { product: 'audiolab', code });
    const payload = JSON.parse(Buffer.from(body.licence.payload, 'base64'));
    payload.product = 'lyricvst';
    const forged = { ...body.licence, payload: Buffer.from(JSON.stringify(payload)).toString('base64') };
    assert.equal(checkLicence(forged, [publicKey]), null);
    assert.equal(checkLicence(body.licence, ['11'.repeat(32)]), null);
    assert.ok(checkLicence(body.licence, ['11'.repeat(32), publicKey]), 'any one of several keys');
});

test('wrong product, unknown, malformed, revoked and used-up codes are refused with a reason', async () => {
    const code = admin('create', 'audiolab').trim();
    let r = await post(`${server}/v1/activate`, { product: 'lyricvst', code });
    assert.equal(r.status, 400);
    assert.match(r.body.error, /audioLAB/);
    r = await post(`${server}/v1/activate`, { product: 'lyricvst', code: 'LYRC-00000-00000-00000-00000' });
    assert.equal(r.status, 404);
    r = await post(`${server}/v1/activate`, { product: 'lyricvst', code: 'hello' });
    assert.equal(r.status, 400);
    r = await post(`${server}/v1/activate`, { product: 'photoshop', code });
    assert.equal(r.status, 400);

    for (let i = 0; i < 3; ++i) assert.equal((await post(`${server}/v1/activate`, { product: 'audiolab', code })).status, 200);
    r = await post(`${server}/v1/activate`, { product: 'audiolab', code });
    assert.equal(r.status, 403);
    assert.match(r.body.error, /3 times.*help@example\.com/);
    admin('reset', code);
    assert.equal((await post(`${server}/v1/activate`, { product: 'audiolab', code })).status, 200, 'reset gives it back');

    admin('revoke', code);
    r = await post(`${server}/v1/activate`, { product: 'audiolab', code });
    assert.equal(r.status, 403);
    assert.match(r.body.error, /no longer valid/);
    admin('restore', code);
    assert.equal((await post(`${server}/v1/activate`, { product: 'audiolab', code })).status, 200);

    const bad = await fetch(`${server}/v1/activate`, { method: 'POST', body: 'not json' });
    assert.equal(bad.status, 400);
});

test('the shop creates codes with its token, one per order', async () => {
    let r = await post(`${server}/v1/codes`, { product: 'lyricvst', order: 'A1' });
    assert.equal(r.status, 401);
    r = await post(`${server}/v1/codes`, { product: 'lyricvst', order: 'A1' }, { Authorization: 'Bearer wrong-secret' });
    assert.equal(r.status, 401);
    const auth = { Authorization: 'Bearer shop-secret' };
    r = await post(`${server}/v1/codes`, { product: 'lyricvst', order: 'A1', email: 'sam@example.com' }, auth);
    assert.equal(r.status, 200);
    const again = await post(`${server}/v1/codes`, { product: 'lyricvst', order: 'A1' }, auth);
    assert.equal(again.body.code, r.body.code, 'a retried webhook gets the same code');
    const other = await post(`${server}/v1/codes`, { product: 'audiolab', order: 'A1' }, auth);
    assert.match(other.body.code, /^ALAB-/);
    assert.equal((await post(`${server}/v1/activate`, { product: 'lyricvst', code: r.body.code })).status, 200);
});

test('a licence file by hand, for a buyer who is never online', () => {
    const code = admin('create', 'lyricvst').trim();
    const out = path.join(scratch, 'by-hand.licence');
    admin('licence', code, '--out', out);
    assert.match(admin('verify', out), /Valid/);
    const licence = JSON.parse(readFileSync(out, 'utf8'));
    licence.signature = Buffer.alloc(64).toString('base64');
    writeFileSync(out, JSON.stringify(licence));
    assert.throws(() => admin('verify', out));
});

test('guessing is slowed down', async () => {
    const limited = await startServer({ ACTIVATION_RATE: '3' });
    const statuses = [];
    for (let i = 0; i < 5; ++i)
        statuses.push((await post(`${limited}/v1/activate`, { product: 'lyricvst', code: 'LYRC-00000-00000-00000-00000' })).status);
    assert.deepEqual(statuses, [404, 404, 404, 429, 429]);
    assert.equal((await fetch(`${limited}/health`)).status, 200);
});
