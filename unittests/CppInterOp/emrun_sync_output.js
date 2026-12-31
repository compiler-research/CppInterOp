// Sends the tests' output to emrun in batches of lines, with synchronous
// requests.
//
// emrun's --post-js posts each line with an asynchronous XMLHttpRequest. The
// tests hold the page's main thread from the first test to the last, so the
// browser cannot finish any of those requests before the suite ends. Chromium
// keeps a shared memory buffer for each of them until then, and the thousand
// lines the suite prints can exhaust the renderer's file descriptors or memory.
// The renderer then dies without a word, and emrun waits for an exit that never
// comes. A synchronous request completes before the output call returns, so
// none of them accumulate. One request per line is too slow on Windows, where
// each takes a large part of a second, so lines are sent in batches: when a
// batch reaches MaxLines lines or MaxChars characters, when MaxDelayMs have
// passed since the last request (checked on each line: no timer runs while
// main() does), when output switches between out and err, and before the page
// reports its exit to emrun. A timer set when a batch starts sends whatever is
// left once the main thread is free again, after an abort, a trap or an
// uncaught exception. A test that hangs never frees it, so its last second of
// output or less is not delivered, as with emrun's asynchronous requests.
//
// This replaces the out and err that emrun's --post-js installed, speaking the
// same protocol: one message per request, "^out^" or "^err^", a sequence
// number that starts at 1, "^", and the URI-encoded text. emrun prints the
// text as it is, so a message can hold several lines.
//
// It relies on preRun running after emrun's --post-js has assigned out and
// err. That holds for these tests: they are not built with MODULARIZE, and
// their preloaded files and asynchronous compilation delay run() until the
// whole script has run. If that changes, the check before main prints a
// warning instead of silently leaving emrun's asynchronous requests in place.
Module['preRun'] = [].concat(Module['preRun'] || [], () => {
  // The condition under which emrun's --post-js (emsdk 6.0.8) replaces out
  // and err.
  if (!(globalThis.window && globalThis.document &&
        (typeof ENVIRONMENT_IS_PTHREAD == 'undefined' ||
         !ENVIRONMENT_IS_PTHREAD)))
    return;
  if (document.URL.search('localhost') == -1 &&
      document.URL.search(':6931/') == -1)
    return;
  var MaxLines = 64;
  var MaxChars = 16384;
  var MaxDelayMs = 1000;
  var send = XMLHttpRequest.prototype.send;
  var seq = 1;
  var kind = 'out';
  var lines = [];
  var chars = 0;
  var lastSend = performance.now();
  var flush = () => {
    if (!lines.length)
      return;
    var text = lines.join('\n');
    lines = [];
    chars = 0;
    var http = new XMLHttpRequest();
    http.open('POST', 'stdio.html', false);
    try {
      send.call(http, '^' + kind + '^' + seq++ + '^' + encodeURIComponent(text));
    } catch (e) {
      // The server is gone, e.g. emrun gave up on the page: the lines can only
      // reach the page and the console now.
    }
    lastSend = performance.now();
  };
  var add = (k, text) => {
    if (k != kind) {
      flush();
      kind = k;
    }
    if (!lines.length)
      setTimeout(flush, 0);
    lines.push(text);
    chars += text.length;
    if (lines.length >= MaxLines || chars >= MaxChars ||
        performance.now() - lastSend >= MaxDelayMs)
      flush();
  };
  // emrun's --post-js reports the exit with a synchronous request whose body
  // starts with "^exit^"; emrun stops reading output once it has it.
  XMLHttpRequest.prototype.send = function(body) {
    if (typeof body == 'string' && body.startsWith('^exit^'))
      flush();
    return send.apply(this, arguments);
  };
  // What emrun's out and err pass each line on to.
  var print = Module['print'] || console.log.bind(console);
  var printErr = Module['printErr'] || console.error.bind(console);
  var batchedOut = (out = (text) => {
    add('out', text);
    print(text);
  });
  var batchedErr = (err = (text) => {
    add('err', text);
    printErr(text);
  });
  var onRuntimeInitialized = Module['onRuntimeInitialized'];
  Module['onRuntimeInitialized'] = () => {
    if (out !== batchedOut || err !== batchedErr) {
      flush();
      err('emrun_sync_output.js: out and err were replaced after preRun; ' +
          'output goes to emrun asynchronously');
    }
    onRuntimeInitialized?.();
  };
});
