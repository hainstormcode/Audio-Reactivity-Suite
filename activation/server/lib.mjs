// The activation server's pieces, shared by server.mjs and admin.mjs: the
// products, purchase codes, the code store and the licence signer.
// Node 18 or later, no dependencies. See ACTIVATION.md.
import { createHash, createPrivateKey, createPublicKey, generateKeyPairSync, randomInt, sign, verify } from 'node:crypto';
import { existsSync, mkdirSync, readFileSync, renameSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

export const serverDir = path.dirname(fileURLToPath(import.meta.url));
export const dataDir = path.resolve(process.env.ACTIVATION_DATA ?? path.join(serverDir, 'data'));
// The plug-ins' build reads its public keys and the server's address here.
export const clientConfigFile = path.resolve(process.env.ACTIVATION_CLIENT_CONFIG ?? path.join(serverDir, '..', 'config.json'));

// Product ids are what the plug-ins send and what licences name.
export const products = {
    lyricvst: { name: 'lyricVST', prefix: 'LYRC' },
    audiolab: { name: 'audioLAB', prefix: 'ALAB' },
};

// --- Purchase codes -------------------------------------------------------------
// LYRC-XXXXX-XXXXX-XXXXX-XXXXX: the product's prefix and 20 characters of
// Crockford base32 (100 random bits: not guessable). Typing is forgiving:
// any case, spaces or dashes anywhere, O for 0 and I or L for 1.

const alphabet = '0123456789ABCDEFGHJKMNPQRSTVWXYZ';

export function newCode(product) {
    let body = '';
    for (let i = 0; i < 20; ++i) body += alphabet[randomInt(32)];
    return `${products[product].prefix}-${body.match(/.{5}/g).join('-')}`;
}

// The canonical form of a typed code, or null when it cannot be one.
export function normaliseCode(typed, product) {
    let text = String(typed ?? '').toUpperCase().replace(/[\s-]/g, '');
    const prefix = Object.values(products).map(p => p.prefix).find(p => text.startsWith(p));
    if (prefix) text = text.slice(prefix.length);
    text = text.replace(/O/g, '0').replace(/[IL]/g, '1');
    if (text.length !== 20 || [...text].some(c => !alphabet.includes(c))) return null;
    const usedPrefix = prefix ?? products[product]?.prefix;
    if (!usedPrefix) return null;
    return `${usedPrefix}-${text.match(/.{5}/g).join('-')}`;
}

export function productOfCode(code) {
    return Object.keys(products).find(id => code.startsWith(products[id].prefix + '-'));
}

// --- The store --------------------------------------------------------------------
// One JSON file, re-read for every request and replaced atomically on every
// change, so admin.mjs can edit it while the server runs. Plenty for a few
// hundred thousand codes; move to a database beyond that.

const storeFile = () => path.join(dataDir, 'codes.json');

export function loadStore() {
    if (!existsSync(storeFile())) return { codes: {} };
    return JSON.parse(readFileSync(storeFile(), 'utf8'));
}

export function saveStore(store) {
    mkdirSync(dataDir, { recursive: true });
    const temporary = `${storeFile()}.${process.pid}.saving`;
    writeFileSync(temporary, JSON.stringify(store, null, 1));
    renameSync(temporary, storeFile());
}

export function addCode(store, product, { email = '', name = '', order = '', note = '' } = {}) {
    let code;
    do code = newCode(product); while (store.codes[code]);
    store.codes[code] = { product, created: new Date().toISOString(), email, name, order, note, revoked: false, activations: [] };
    return code;
}

// --- Signing ------------------------------------------------------------------------
// Ed25519. The private key never leaves this server's data folder; the
// plug-ins carry only the public key (32 bytes, as hex in config.json).

const keyFile = () => path.join(dataDir, 'signing-key.pem');

export function hasSigningKey() {
    return existsSync(keyFile());
}

export function createSigningKey() {
    mkdirSync(dataDir, { recursive: true });
    const { privateKey } = generateKeyPairSync('ed25519');
    writeFileSync(keyFile(), privateKey.export({ type: 'pkcs8', format: 'pem' }), { mode: 0o600 });
}

export function signingKey() {
    if (!hasSigningKey()) throw new Error(`No signing key in ${dataDir}: run "node admin.mjs keygen" first`);
    return createPrivateKey(readFileSync(keyFile()));
}

export function publicKeyHex(privateKey = signingKey()) {
    const jwk = createPublicKey(privateKey).export({ format: 'jwk' });
    return Buffer.from(jwk.x, 'base64url').toString('hex');
}

function publicKeyFromHex(hex) {
    return createPublicKey({ key: { kty: 'OKP', crv: 'Ed25519', x: Buffer.from(hex, 'hex').toString('base64url') }, format: 'jwk' });
}

// --- Licences -------------------------------------------------------------------------
// A licence file is JSON: `payload` (base64 of the licence's own JSON) and
// `signature` (base64 of the Ed25519 signature of exactly those bytes), plus a
// note for whoever opens the file. The plug-in checks the signature and the
// product, and nothing else: no expiry, no computer, no server.

export function licenceId(code) {
    return createHash('sha256').update(code).digest('hex').slice(0, 16);
}

// The licence for a code. The same code always gives the same file (its
// date is the code's first activation), wherever it is activated.
export function makeLicence(code, record, privateKey = signingKey()) {
    const payload = { v: 1, product: record.product, id: licenceId(code) };
    if (record.name) payload.licensee = record.name;
    if (record.email) payload.email = record.email;
    payload.issued = (record.activations[0]?.at ?? new Date().toISOString()).slice(0, 10);
    const bytes = Buffer.from(JSON.stringify(payload), 'utf8');
    const productName = products[record.product].name;
    return {
        about: `${productName} licence. Keep a copy: it activates ${productName} on your computers, offline, for good.`,
        payload: bytes.toString('base64'),
        signature: sign(null, bytes, privateKey).toString('base64'),
    };
}

// The licence's details when its signature matches one of the public keys.
export function checkLicence(licence, publicKeys) {
    const bytes = Buffer.from(licence.payload ?? '', 'base64');
    const signature = Buffer.from(licence.signature ?? '', 'base64');
    if (signature.length !== 64) return null;
    if (!publicKeys.some(hex => verify(null, bytes, publicKeyFromHex(hex), signature))) return null;
    return JSON.parse(bytes.toString('utf8'));
}

// --- The plug-ins' build configuration ------------------------------------------------

export function readClientConfig() {
    return JSON.parse(readFileSync(clientConfigFile, 'utf8'));
}

export function writeClientConfig(config) {
    writeFileSync(clientConfigFile, JSON.stringify(config, null, 4) + '\n');
}
