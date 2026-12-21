#include "standalone/ow_mcp_server.h"

#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#endif

int main(int argc, char **argv)
{
    ow_mcp_server *srv;
    int i;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            fprintf(stdout,
                    "openoutwars-mcp 0.4.0 — OpenOutwars Engine MCP Server (JSON-RPC 2.0 stdio)\n"
                    "Tools: load_mission, step_frames, send_input, read_state, run_replay, capture_frame, compare_trace\n");
            return 0;
        }
    }

#if defined(_WIN32)
    (void)_setmode(_fileno(stdin), _O_BINARY);
    (void)_setmode(_fileno(stdout), _O_BINARY);
#endif

    srv = ow_mcp_server_create(NULL);
    if (srv == NULL) {
        return 1;
    }
    (void)ow_mcp_server_run_stdio(srv, stdin, stdout);
    ow_mcp_server_destroy(srv);
    return 0;
}
