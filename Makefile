CFLAGS := -g

main: src/main.c
	cc src/main.c $(CFLAGS) -o main
