// ui/js is shipped as one classic script (build_page.py joins JS_FILES), so every file
// shares one global scope: top-level names are globals for the other files.
const fs = require('node:fs');
const path = require('node:path');

const jsFiles = [...fs.readFileSync(path.join(__dirname, 'build_page.py'), 'utf8')
  .match(/JS_FILES\s*=\s*\[([\s\S]*?)\]/)[1].matchAll(/"([^"]+)"/g)].map(m => m[1]);

// Top level means column 0 in this codebase (CODING.md style). A name declared in two files
// silently overrides at runtime, so it is an error here rather than a lint warning.
const declared = {};
for (const f of jsFiles) {
  const text = fs.readFileSync(path.join(__dirname, 'ui', f), 'utf8');
  for (const line of text.split('\n')) {
    const m = line.match(/^(?:async\s+)?(?:function\s*\*?|const|let|class)\s+([A-Za-z_$][\w$]*)/);
    if (!m) continue;
    if (declared[m[1]]) throw new Error(`top-level name "${m[1]}" is declared in both ${declared[m[1]]} and ${f}`);
    declared[m[1]] = f;
  }
}
const shared = Object.fromEntries(Object.keys(declared).map(n => [n, 'writable']));

const readonly = names => Object.fromEntries(names.map(n => [n, 'readonly']));
const browser = readonly(['window', 'document', 'fetch', 'navigator', 'localStorage', 'setTimeout', 'clearTimeout',
  'setInterval', 'clearInterval', 'location', 'URL', 'URLSearchParams', 'Blob', 'FileReader', 'AbortController',
  'console', 'FormData', 'performance', 'alert', 'confirm', 'prompt', 'requestAnimationFrame', 'history', 'Event']);
const nodeGlobals = readonly(['require', 'module', 'process', '__dirname', '__filename', 'console', 'Buffer',
  'setTimeout', 'clearTimeout', 'setInterval', 'clearInterval', 'setImmediate', 'URL', 'URLSearchParams',
  'AbortController', 'DOMException', 'Response', 'globalThis', 'queueMicrotask', 'structuredClone']);

// ESLint 10.1's js.configs.recommended, by name: @eslint/js cannot be required here because CI runs
// eslint through npx with no local node_modules.
const recommended = Object.fromEntries([
  'constructor-super', 'for-direction', 'getter-return', 'no-async-promise-executor', 'no-case-declarations',
  'no-class-assign', 'no-compare-neg-zero', 'no-cond-assign', 'no-const-assign', 'no-constant-binary-expression',
  'no-constant-condition', 'no-control-regex', 'no-debugger', 'no-delete-var', 'no-dupe-args',
  'no-dupe-class-members', 'no-dupe-else-if', 'no-dupe-keys', 'no-duplicate-case', 'no-empty',
  'no-empty-character-class', 'no-empty-pattern', 'no-empty-static-block', 'no-ex-assign', 'no-extra-boolean-cast',
  'no-fallthrough', 'no-func-assign', 'no-global-assign', 'no-import-assign', 'no-invalid-regexp',
  'no-irregular-whitespace', 'no-loss-of-precision', 'no-misleading-character-class', 'no-new-native-nonconstructor',
  'no-nonoctal-decimal-escape', 'no-obj-calls', 'no-octal', 'no-prototype-builtins', 'no-redeclare',
  'no-regex-spaces', 'no-self-assign', 'no-setter-return', 'no-shadow-restricted-names', 'no-sparse-arrays',
  'no-this-before-super', 'no-unassigned-vars', 'no-undef', 'no-unexpected-multiline', 'no-unreachable',
  'no-unsafe-finally', 'no-unsafe-negation', 'no-unsafe-optional-chaining', 'no-unused-labels',
  'no-unused-private-class-members', 'no-unused-vars', 'no-useless-assignment', 'no-useless-backreference',
  'no-useless-catch', 'no-useless-escape', 'no-with', 'preserve-caught-error', 'require-yield', 'use-isnan',
  'valid-typeof',
].map(r => [r, 'error']));

const common = {
  ...recommended,
  'no-redeclare': ['error', { builtinGlobals: false }], 'no-var': 'error',
  eqeqeq: ['error', 'always', { null: 'ignore' }], 'no-empty': ['error', { allowEmptyCatch: true }],
  'no-throw-literal': 'error',
};

module.exports = [
  { ignores: ['.pio/**', 'src/**', 'test/native/**'] },
  {
    files: ['ui/js/**/*.js'],
    languageOptions: { ecmaVersion: 2020, sourceType: 'script', globals: { ...browser, ...shared } },
    linterOptions: { reportUnusedDisableDirectives: true },
    rules: {
      ...common,
      // vars: 'local': top-level names are used across files and by the C++ init script.
      'no-unused-vars': ['error', { vars: 'local', args: 'after-used', caughtErrors: 'none' }],
      'no-shadow': ['error', { builtinGlobals: true, hoist: 'all' }],
    },
  },
  {
    files: ['test/**/*.js'],
    languageOptions: { ecmaVersion: 2022, sourceType: 'commonjs', globals: nodeGlobals },
    rules: {
      ...common, 'prefer-const': 'error',
      'no-unused-vars': ['error', { args: 'none', caughtErrors: 'none' }],
    },
  },
];
