package main

import (
	"encoding/json"
	"fmt"
	"net/http"
	"time"

	"go-websocket-gateway/internal/database"
	"go-websocket-gateway/internal/handlers"
	"go-websocket-gateway/internal/models"
	"go-websocket-gateway/internal/telemetry"

	"github.com/gorilla/websocket"

	"github.com/google/uuid"

	gateway "go-websocket-gateway/internal/websocket"
)

var hub = gateway.NewHub()

func main() {
	http.HandleFunc("/", func(w http.ResponseWriter, r *http.Request) {
		fmt.Fprintf(w, "Gateway running")
	})

	http.HandleFunc(
		"/api/devices",
		handlers.DevicesHandler,
	)

	http.HandleFunc(
		"/api/latest",
		handlers.LatestTelemetryHandler,
	)

	http.HandleFunc("/ws", wsHandler)

	http.HandleFunc("/devices", func(w http.ResponseWriter, r *http.Request) {
		devices := hub.List()

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(devices)
	})

	http.HandleFunc(
		"/relay-off",
		func(w http.ResponseWriter, r *http.Request) {

			deviceID := r.URL.Query().Get(
				"device_id",
			)

			cmd := models.Command{
				CommandID: uuid.NewString(),
				Action:    "relay_off",
			}

			pending := &models.PendingCommand{
				CommandID: cmd.CommandID,
				DeviceID:  deviceID,
				Action:    cmd.Action,
				SentAt:    time.Now(),
			}

			hub.AddPending(pending)

			err := hub.SendToDevice(
				deviceID,
				map[string]any{
					"type": "command",
					"data": cmd,
				},
			)

			if err != nil {

				http.Error(
					w,
					err.Error(),
					http.StatusNotFound,
				)

				return
			}

			w.Write([]byte("sent"))
		},
	)

	go func() {

		ticker := time.NewTicker(
			30 * time.Second,
		)

		for range ticker.C {

			offline := hub.OfflineDevices(
				90 * time.Second,
			)

			for _, id := range offline {

				fmt.Printf(
					"%s heartbeat timeout\n",
					id,
				)
			}
		}

	}()

	go func() {

		ticker := time.NewTicker(
			5 * time.Second,
		)

		for range ticker.C {

			expired := hub.ExpiredCommands(
				30 * time.Second,
			)

			for _, cmd := range expired {

				fmt.Printf(
					"COMMAND TIMEOUT device=%s command=%s action=%s\n",
					cmd.DeviceID,
					cmd.CommandID,
					cmd.Action,
				)

				hub.RemovePending(
					cmd.CommandID,
				)
			}
		}

	}()

	telemetry.InitQueue(100)

	for i := 0; i < 5; i++ {
		telemetry.StartWorker(i + 1)
	}

	if err := database.Connect(); err != nil {
		panic(err)
	}

	fmt.Println("Gateway is running on http://localhost:8080")

	http.ListenAndServe(":8080", nil)
}

var upgrader = websocket.Upgrader{
	CheckOrigin: func(r *http.Request) bool {
		return true
	},
}

func wsHandler(w http.ResponseWriter, r *http.Request) {
	deviceID := r.URL.Query().Get("device_id")

	if deviceID == "" {
		http.Error(
			w,
			"device_id required",
			http.StatusBadRequest,
		)
		return
	}

	// allowedDevices := map[string]bool{
	// 	"KWH001": true,
	// 	"KWH002": true,
	// }

	// if !allowedDevices[deviceID] {
	// 	http.Error(
	// 		w,
	// 		"unauthorized device",
	// 		http.StatusUnauthorized,
	// 	)
	// 	return
	// }

	conn, err := upgrader.Upgrade(w, r, nil)

	if err != nil {
		fmt.Println("upgrade error:", err)
		return
	}

	defer conn.Close()

	client := &gateway.Client{
		DeviceID: deviceID,
		Conn:     conn,
		LastSeen: time.Now(),
	}

	hub.Register(client)

	fmt.Printf(
		"%s connected (online=%d)\n",
		deviceID,
		hub.Count(),
	)

	defer func() {
		hub.Unregister(deviceID)

		fmt.Printf(
			"%s disconnected (online=%d)\n",
			deviceID,
			hub.Count(),
		)

		conn.Close()
	}()

	fmt.Println("connected:", deviceID)

	for {
		_, msg, err := conn.ReadMessage()

		if err != nil {
			fmt.Printf("device disconnected: %s\n", deviceID)
			break
		}

		var newMsg models.Message

		if err := json.Unmarshal(msg, &newMsg); err != nil {
			fmt.Println("invalid message format:", err)
			continue
		}

		switch newMsg.Type {

		case "heartbeat":

			hub.UpdateHeartbeat(deviceID)

			fmt.Printf(
				"heartbeat %s\n",
				deviceID,
			)

		case "telemetry":

			var t models.Telemetry

			err := json.Unmarshal(
				newMsg.Data,
				&t,
			)

			if err != nil {
				continue
			}

			msg := models.TelemetryMessage{
				DeviceID:  deviceID,
				Telemetry: t,
			}

			select {

			case telemetry.Queue <- msg:

			default:

				fmt.Printf(
					"telemetry queue full device=%s\n",
					deviceID,
				)
			}

		case "ack":

			var ack models.Ack

			err := json.Unmarshal(
				newMsg.Data,
				&ack,
			)

			if err != nil {
				continue
			}

			hub.RemovePending(
				ack.CommandID,
			)

			fmt.Printf(
				"ack from %s: command_id=%s status=%s\n",
				deviceID,
				ack.CommandID,
				ack.Status,
			)
		}

		// if err := conn.WriteMessage(
		// 	websocket.TextMessage,
		// 	[]byte("telemetry received"),
		// ); err != nil {
		// 	fmt.Println("write error:", err)
		// 	break
		// }
	}
}
