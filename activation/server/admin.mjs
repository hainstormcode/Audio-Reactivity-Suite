// Managing the activation server (run it where the server's data folder is):
//
//   node admin.mjs keygen                      make the signing key (once, ever) and put its
//                                              public key in ../config.json for the plug-ins' build
//   node admin.mjs pubkey                      print the public key
//   node admin.mjs create <product> [count] [--email e] [--name n] [--order o] [--csv file]
//                                              make codes (product: lyricvst or audiolab)
//   node admin.mjs list [product]              every code, its activations and state
//   node admin.mjs show <code>                 one code, with where it was activated
//   node admin.mjs revoke <code>               refuse future activations (a refund, a leaked code)
//   node admin.mjs restore <code>              undo revoke
//   node admin.mjs reset <code>                forget its activations (a buyer who ran out)
//   node admin.mjs licence <code> [--out file] a licence file by hand, for a buyer who can
//                                              never be online (they load it in the plug-in)
//   node admin.mjs verify <licence file>       check a licence file against config.json's keys
//
// ACTIVATION_DATA sets the data folder, as for the server.
import { writeFileSync, readFileSync } from 'node:fs';
import {
    addCode, checkLicence, createSigningKey, dataDir, hasSigningKey, licenceId, loadStore, makeLicence,
    normaliseCode, products, publicKeyHex, readClientConfig, saveStore, writeClientConfig,
} from './lib.mjs';

const [command, ...rest] = process.argv.slice(2);
const options = {};
const positional = [];
for (let i = 0; i < rest.length; ++i) {
    if (rest[i].startsWith('--')) options[rest[i].slice(2)] = rest[++i] ?? '';
    else positional.push(rest[i]);
}

function fail(message) {
    console.error(message);
    process.exit(1);
}

function findCode(store, typed) {
    const code = normaliseCode(typed) ?? fail(`Not a code: ${typed}`);
    return [code, store.codes[code] ?? fail(`No such code: ${code}`)];
}

switch (command) {
    case 'keygen': {
        if (hasSigningKey())
            fail(`There is already a signing key in ${dataDir}. Never replace it: every licence ever issued is signed with it.`);
        createSigningKey();
        const hex = publicKeyHex();
        console.log(`Signing key: ${dataDir}/signing-key.pem (secret: back it up somewhere safe, never commit it)`);
        console.log(`Public key:  ${hex}`);
        try {
            const config = readClientConfig();
            config.publicKeys = [...new Set([...(config.publicKeys ?? []), hex])];
            writeClientConfig(config);
            console.log('Added to activation/config.json: builds from now on ask for activation (ACTIVATION.md).');
        } catch {
            console.log('Add the public key to "publicKeys" in activation/config.json in the plug-ins\' source.');
        }
        break;
    }
    case 'pubkey':
        console.log(publicKeyHex());
        break;
    case 'create': {
        const [product, count = '1'] = positional;
        if (!products[product]) fail(`Product must be one of: ${Object.keys(products).join(', ')}`);
        if (!(Number.isInteger(Number(count)) && Number(count) > 0)) fail(`Not a number of codes: ${count}`);
        const store = loadStore();
        const codes = Array.from({ length: Number(count) }, () =>
            addCode(store, product, { email: options.email, name: options.name, order: options.order }));
        saveStore(store);
        if (options.csv) writeFileSync(options.csv, codes.join('\n') + '\n');
        console.log(codes.join('\n'));
        break;
    }
    case 'list': {
        const [product] = positional;
        for (const [code, r] of Object.entries(loadStore().codes)) {
            if (product && r.product !== product) continue;
            console.log([code, `${r.activations.length} activation(s)`, r.revoked ? 'REVOKED' : '', r.email, r.order]
                .filter(Boolean).join('  '));
        }
        break;
    }
    case 'show': {
        const [code, record] = findCode(loadStore(), positional[0]);
        console.log(JSON.stringify({ code, licenceId: licenceId(code), ...record }, null, 2));
        break;
    }
    case 'revoke':
    case 'restore':
    case 'reset': {
        const store = loadStore();
        const [code, record] = findCode(store, positional[0]);
        if (command === 'reset') record.activations = [];
        else record.revoked = command === 'revoke';
        saveStore(store);
        console.log(`${code}: ${command === 'reset' ? 'activations cleared' : command === 'revoke' ? 'revoked' : 'restored'}`);
        break;
    }
    case 'licence': {
        const store = loadStore();
        const [code, record] = findCode(store, positional[0]);
        if (record.activations.length === 0) {
            record.activations.push({ at: new Date().toISOString(), computer: '(licence file issued by hand)', version: '' });
            saveStore(store);
        }
        const text = JSON.stringify(makeLicence(code, record), null, 2) + '\n';
        const out = options.out ?? `${products[record.product].name}.licence`;
        writeFileSync(out, text);
        console.log(`Wrote ${out}: the buyer chooses "Use a licence file" in ${products[record.product].name}.`);
        break;
    }
    case 'verify': {
        const licence = JSON.parse(readFileSync(positional[0] ?? fail('Which licence file?'), 'utf8'));
        const details = checkLicence(licence, readClientConfig().publicKeys ?? []);
        if (!details) fail('Not valid: its signature matches none of the keys in activation/config.json.');
        console.log('Valid:', JSON.stringify(details));
        break;
    }
    default:
        console.log(readFileSync(new URL(import.meta.url), 'utf8').split('\n').filter(l => l.startsWith('//')).map(l => l.slice(3)).join('\n'));
        process.exit(command ? 1 : 0);
}
