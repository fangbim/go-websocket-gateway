package handlers

import (
	"encoding/json"
	"go-websocket-gateway/internal/repository"
	"net/http"
)

func DevicesHandler(
	w http.ResponseWriter,
	r *http.Request,
) {

	devices, err := repository.GetDevices()

	if err != nil {

		http.Error(
			w,
			err.Error(),
			http.StatusInternalServerError,
		)

		return
	}

	w.Header().Set(
		"Content-Type",
		"application/json",
	)

	json.NewEncoder(w).Encode(
		devices,
	)
}

func LatestTelemetryHandler(
	w http.ResponseWriter,
	r *http.Request,
) {

	deviceID :=
		r.URL.Query().Get(
			"device_id",
		)

	data, err :=
		repository.GetLatestTelemetry(
			deviceID,
		)

	if err != nil {

		http.Error(
			w,
			err.Error(),
			http.StatusNotFound,
		)

		return
	}

	json.NewEncoder(w).Encode(
		data,
	)
}
