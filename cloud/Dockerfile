FROM golang:1.24-alpine AS builder
WORKDIR /src
COPY go.mod go.sum ./
RUN go mod download
COPY . .
RUN CGO_ENABLED=0 go build -trimpath -ldflags="-s -w" -o /out/spirat-cloud ./cmd/spirat-cloud

FROM scratch
COPY --from=builder /etc/ssl/certs/ca-certificates.crt /etc/ssl/certs/
COPY --from=builder /out/spirat-cloud /spirat-cloud
EXPOSE 8080
ENTRYPOINT ["/spirat-cloud"]
