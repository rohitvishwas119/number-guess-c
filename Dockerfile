FROM gcc:latest
WORKDIR /app
COPY . .
RUN gcc server.c -o game
CMD ["./game"]