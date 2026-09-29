// The plug-in's own activation code against a real activation server:
//   node e2e.mjs <path to LyricVSTLicenceChecks>
// (CTest runs it as LyricVSTActivationEndToEnd.) Makes a signing key and codes
// in a temporary folder, starts the server there over plain HTTP on this
// computer, and lets the checks activate as a buyer would.
import { spawn, execFileSync } from 'node:child_process';
import { mkdtempSync, rmSync, writeFileSync, readFileSync } from 'node:fs';
import { createServer } from 'node:net';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const checks = process.argv[2];
if (!checks) {
    console.error('Usage: node e2e.mjs <LyricVSTLicenceChecks>');
    process.exit(2);
}
const scratch = mkdtempSync(path.join(tmpdir(), 'activation-e2e-'));
const env = {
    ...process.env,
    ACTIVATION_DATA: path.join(scratch, 'data'),
    ACTIVATION_CLIENT_CONFIG: path.join(scratch, 'config.json'),
};
const admin = (...args) => execFileSync(process.execPath, [path.join(here, 'admin.mjs'), ...args], { env, encoding: 'utf8' });

let server;
function finish(code) {
    server?.kill();
    rmSync(scratch, { recursive: true, force: true });
    process.exit(code);
}

writeFileSync(env.ACTIVATION_CLIENT_CONFIG, JSON.stringify({ publicKeys: [] }));
admin('keygen');
const key = JSON.parse(readFileSync(env.ACTIVATION_CLIENT_CONFIG, 'utf8')).publicKeys[0];
const code = admin('create', 'lyricvst', '--name', 'Jane Doe').trim();
const otherProductCode = admin('create', 'audiolab').trim();

const port = await new Promise(resolve => {
    const probe = createServer().listen(0, () => {
        const { port } = probe.address();
        probe.close(() => resolve(port));
    });
});
server = spawn(process.execPath, [path.join(here, 'server.mjs')], { env: { ...env, PORT: String(port) }, stdio: ['ignore', 'pipe', 'inherit'] });
await new Promise(resolve => server.stdout.on('data', data => String(data).includes('Activation server') && resolve()));

const run = spawn(checks, ['--server', `http://127.0.0.1:${port}/v1/activate`, '--code', code,
                           '--other-product-code', otherProductCode, '--key', key], { stdio: 'inherit' });
run.on('exit', status => {
    if (status === 0 && !admin('show', code).includes('"computer"')) {
        console.error('The server did not record the activation');
        finish(1);
    }
    finish(status ?? 1);
});
