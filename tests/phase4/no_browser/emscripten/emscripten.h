#ifndef OW_TEST_NO_BROWSER_H
#define OW_TEST_NO_BROWSER_H

/* A stand-in for Emscripten's header, so that C code for the browser can be built and tested without one. What is
 * JavaScript there is a function here that the test has. */

#define EMSCRIPTEN_KEEPALIVE
#define EM_JS(ret, name, params, ...) ret name params

#endif /* OW_TEST_NO_BROWSER_H */
