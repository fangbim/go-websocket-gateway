package repository

import (
	"context"

	"go-websocket-gateway/internal/database"
	"go-websocket-gateway/internal/models"
)

func InsertTelemetry(
	msg models.TelemetryMessage,
) error {

	_, err := database.DB.Exec(
		context.Background(),
		`
		INSERT INTO telemetry
		(
			device_id,
			voltage,
			current,
			power,
			energy
		)
		VALUES
		(
			$1,$2,$3,$4,$5
		)
		`,
		msg.DeviceID,
		msg.Voltage,
		msg.Current,
		msg.Power,
		msg.Energy,
	)

	return err
}
