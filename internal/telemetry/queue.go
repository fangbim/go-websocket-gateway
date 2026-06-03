package telemetry

import "go-websocket-gateway/internal/models"

var Queue chan models.TelemetryMessage

func InitQueue(size int) {
	Queue = make(chan models.TelemetryMessage, size)
}
