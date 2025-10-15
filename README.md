# cdochat

This is a simple chat software implemented using a client-server architecture. It was mainly done as a UNIX network programming exercise.
The server is implemented as a daemon and the client is implemented with a graphical user interface using the GTK library.
Both client and server are written in C.

## Screenshot of the client

![This is a screenshot of cdochat](/screenshot_2025_10_15.png "Screenshot of cdochat")

## Building

In order to build the client, you need to have GTK 4 installed on your system. The server has no external dependencies.

```
$ make
```

## Running the server

The server is running as a daemon. You can start it as follows:

```
$ cdochatd 12345
```

This command starts the server and it will listen for connections on port 12345.

Log messages can be observed, for example, using ```journalctl -f```.

Stopping the server can be achieved by sending SIGTERM or SIGINT. For example using:

```
$ pkill -f cdochatd
```

## Running the client

The client can be started as follows:

```
$ cdochat 127.0.0.1 12345 ExampleUser
```

