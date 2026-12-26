CC=gcc
CFLAGS=-Wall

all: server client

server:
	$(CC) server.c -o server

client:
	$(CC) client.c -o client

clean:
	rm -f server client
	rm -f *.csv
	rm -f *.txt
	rm -f graph_script.gp
	rm -rf graphs
	rm -rf screenshots
