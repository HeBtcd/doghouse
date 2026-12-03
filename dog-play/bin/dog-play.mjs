#!/usr/bin/env node
import { fileURLToPath } from 'node:url'
import { dirname, join } from 'node:path'
import { createRequire } from 'node:module'

const here = dirname(fileURLToPath(import.meta.url))
const require = createRequire(import.meta.url)
const cli = require.resolve('tsx/cli')
const src = join(here, '..', 'src', 'cli.ts')
const { spawn } = await import('node:child_process')
const p = spawn(process.execPath, [cli, src, ...process.argv.slice(2)], { stdio: 'inherit' })
p.on('close', code => process.exit(code ?? 1))
