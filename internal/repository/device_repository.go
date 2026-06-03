package repository

import (
	"context"

	"go-websocket-gateway/internal/database"
	"go-websocket-gateway/internal/models"
)

func GetDevices() ([]string, error) {

	rows, err := database.DB.Query(
		context.Background(),
		`
		SELECT DISTINCT device_id
		FROM telemetry
		ORDER BY device_id
		`,
	)

	if err != nil {
		return nil, err
	}

	defer rows.Close()

	var devices []string

	for rows.Next() {

		var id string

		if err := rows.Scan(&id); err != nil {
			return nil, err
		}

		devices = append(devices, id)
	}

	return devices, nil
}

func GetLatestTelemetry(
	deviceID string,
) (*models.TelemetryMessage, error) {

	row := database.DB.QueryRow(
		context.Background(),
		`
		SELECT
			device_id,
			voltage,
			current,
			power,
			energy
		FROM telemetry
		WHERE device_id=$1
		ORDER BY created_at DESC
		LIMIT 1
		`,
		deviceID,
	)

	var msg models.TelemetryMessage

	err := row.Scan(
		&msg.DeviceID,
		&msg.Voltage,
		&msg.Current,
		&msg.Power,
		&msg.Energy,
	)

	if err != nil {
		return nil, err
	}

	return &msg, nil
}
