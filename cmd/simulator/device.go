package main

import (
	"fmt"
	"log"
	"math/rand"
	"sync"
	"time"

	"github.com/gorilla/websocket"
)

type Device struct {
	ID      string
	Conn    *websocket.Conn
	WriteMu sync.Mutex
}

var lokalUrl = "ws://localhost:8080/ws?device_id=%s"
var prodCloudflareUrl = "wss://jeremy-filter-kijiji-wichita.trycloudflare.com/ws?device_id=%s"

func NewDevice(id string) (*Device, error) {

	url := fmt.Sprintf(
		lokalUrl,
		id,
	)

	conn, _, err := websocket.DefaultDialer.Dial(url, nil)

	if err != nil {
		return nil, err
	}

	return &Device{
		ID:   id,
		Conn: conn,
	}, nil
}

func (d *Device) WriteJSON(v any) error {
	d.WriteMu.Lock()
	defer d.WriteMu.Unlock()

	return d.Conn.WriteJSON(v)
}

func (d *Device) heartbeatLoop() {
	ticker := time.NewTicker(5 * time.Second)

	defer ticker.Stop()

	for range ticker.C {
		payload := map[string]any{
			"type": "heartbeat",
		}

		d.WriteJSON(payload)
	}
}

func (d *Device) telemetryLoop() {

	ticker := time.NewTicker(
		10 * time.Second,
	)

	defer ticker.Stop()

	for range ticker.C {

		voltage := 218 + rand.Float64()*4

		current := 3 + rand.Float64()*2

		power := voltage * current

		payload := map[string]any{
			"type": "telemetry",
			"data": map[string]any{
				"voltage": voltage,
				"current": current,
				"power":   power,
				"energy":  rand.Float64() * 10000,
			},
		}

		d.WriteJSON(payload)
	}
}

func (d *Device) readLoop() {

	for {

		var msg map[string]any

		err := d.Conn.ReadJSON(&msg)

		if err != nil {
			log.Printf(
				"%s read error: %v\n",
				d.ID,
				err,
			)
			return
		}

		msgType, _ :=
			msg["type"].(string)

		if msgType != "command" {
			continue
		}

		data :=
			msg["data"].(map[string]any)

		commandID :=
			data["command_id"].(string)

		time.Sleep(
			2 * time.Second,
		)

		ack := map[string]any{
			"type": "ack",
			"data": map[string]any{
				"command_id": commandID,
				"status":     "success",
			},
		}

		d.WriteJSON(ack)
	}
}

func (d *Device) Start() {

	go d.heartbeatLoop()

	go d.telemetryLoop()

	go d.readLoop()
}
