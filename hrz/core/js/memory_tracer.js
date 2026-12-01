// SPDX-FileCopyrightText: Copyright 2026 Siradel
// SPDX-License-Identifier: MIT

// Post-JS of memory profiler builds (`--config=wasm_memory_profiler`), which use Emscripten's
// `--tracing` allocation hooks. Forwards them to the page's memory tracer, if the page installed one
// as `globalThis.hrzMemoryTracer` before loading Horizon.
//
// The handlers are only set on the main thread: Emscripten forwards the calls made on worker
// threads to it, as long as the handlers are listed in INCOMING_MODULE_JS_API.

// The stacks are captured on the thread that allocates, so this is done on every thread. V8 keeps
// 10 frames by default, about half of which are taken by the tracing and allocator frames.
// SpiderMonkey keeps them all and ignores this.
Error.stackTraceLimit = Math.max(Error.stackTraceLimit || 0, 30);

if (typeof window != "undefined" && globalThis.hrzMemoryTracer) {
    const tracer = globalThis.hrzMemoryTracer;
    Module["onMalloc"] = (ptr, size, stack) => tracer.onMalloc(ptr, size, stack);
    Module["onRealloc"] = (oldPtr, newPtr, size, stack) =>
        tracer.onRealloc(oldPtr, newPtr, size, stack);
    Module["onFree"] = (ptr) => tracer.onFree(ptr);
    Module["onSbrkGrow"] = (oldBrk, newBrk, stack) => tracer.onSbrkGrow(oldBrk, newBrk, stack);
    tracer.attach({ getMemorySize: () => wasmMemory.buffer.byteLength });
}
