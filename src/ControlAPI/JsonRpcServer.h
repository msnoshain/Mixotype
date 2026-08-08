#pragma once
#include <JuceHeader.h>
#include "CommandDispatcher.h"
#include <thread>
#include <mutex>
#include <vector>
#include <atomic>

// A JSON-RPC 2.0 server over TCP (newline-delimited messages).
// AI agents connect to the default port 9832 and send one JSON-RPC request
// per line; each request is dispatched and the response is written back.
//
// Implementation notes:
//   - The listener socket is a member so stop() can close it from the calling
//     thread: waitForNextConnection() blocks in accept() (JUCE keeps the
//     socket in blocking mode), and closing the socket unblocks it so the
//     server thread can observe running==false and exit. Without this the
//     thread (and therefore join()/shutdown) would hang forever.
//   - Each client gets its own thread; reads use waitUntilReady + non-blocking
//     read so partial lines accumulate in a buffer until a '\n'.
//   - stop() closes every client socket and joins every client thread before
//     returning, so no thread outlives the CommandDispatcher it references
//     (never detach the threads - a detached thread is a use-after-free risk
//     during application shutdown).
//   - Unparseable lines get a JSON-RPC -32700 parse-error response (id null).
class JsonRpcServer
{
public:
    // Default RPC listening port (AI agents connect here).
    static constexpr int defaultPort = 9832;

    JsonRpcServer(int port = defaultPort);
    ~JsonRpcServer();

    void start(CommandDispatcher& dispatcher);
    void stop();

private:
    int port;
    std::atomic<bool> running{false};
    std::thread serverThread;
    // The listening socket lives on the heap so stop() can close it from the
    // calling thread, unblocking accept() in serverLoop.
    std::unique_ptr<juce::StreamingSocket> listenerSocket;

    // Live client sockets (serverLoop adds, each client thread removes itself
    // before deleting its socket) and the corresponding threads. The thread
    // vector is only touched by the server thread while it is running and by
    // stop() after the server thread has been joined, so it needs no lock;
    // the socket vector is shared with the client threads.
    std::mutex clientsMutex;
    std::vector<juce::StreamingSocket*> clients;
    std::vector<std::thread> clientThreads;

    void serverLoop(CommandDispatcher& dispatcher);
    void handleClient(juce::StreamingSocket* client, CommandDispatcher& dispatcher);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(JsonRpcServer)
};
