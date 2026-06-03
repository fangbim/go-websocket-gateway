package telemetry

import (
	"go-websocket-gateway/internal/models"
	"go-websocket-gateway/internal/repository"
	"log"
)

func Process(
	msg models.TelemetryMessage,
) {
	log.Printf(
		"[WORKER] device=%s voltage=%.2f current=%.2f power=%.2f",
		msg.DeviceID,
		msg.Voltage,
		msg.Current,
		msg.Power,
	)

	err := repository.InsertTelemetry(msg)

	if err != nil {
		log.Printf(
			"[WORKER] failed to insert telemetry for device=%s: %v",
			msg.DeviceID,
			err,
		)

		return
	}
}
