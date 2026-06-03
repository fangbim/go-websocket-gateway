package websocket

import (
	"fmt"
	"sync"
	"time"

	"go-websocket-gateway/internal/models"
)

type Hub struct {
	devices map[string]*Client
	pending map[string]*models.PendingCommand

	mu sync.RWMutex
}

func NewHub() *Hub {
	return &Hub{
		devices: make(map[string]*Client),
		pending: make(map[string]*models.PendingCommand),
	}
}

func (h *Hub) Register(client *Client) {
	h.mu.Lock()
	defer h.mu.Unlock()

	h.devices[client.DeviceID] = client
}

func (h *Hub) Unregister(deviceID string) {
	h.mu.Lock()
	defer h.mu.Unlock()

	delete(h.devices, deviceID)
}

func (h *Hub) Get(deviceID string) (*Client, bool) {
	h.mu.RLock()
	defer h.mu.RUnlock()

	client, exists := h.devices[deviceID]
	return client, exists
}

func (h *Hub) Count() int {
	h.mu.RLock()
	defer h.mu.RUnlock()

	return len(h.devices)
}

func (h *Hub) List() []string {
	h.mu.RLock()
	defer h.mu.RUnlock()

	devices := make([]string, 0, len(h.devices))

	for id := range h.devices {
		devices = append(devices, id)
	}

	return devices
}

func (h *Hub) UpdateHeartbeat(deviceID string) {
	h.mu.Lock()
	defer h.mu.Unlock()

	if client, ok := h.devices[deviceID]; ok {
		client.LastSeen = time.Now()
	}
}

func (h *Hub) OfflineDevices(timeout time.Duration) []string {
	h.mu.RLock()
	defer h.mu.RUnlock()

	var offline []string

	for _, client := range h.devices {
		if time.Since(client.LastSeen) > timeout {
			offline = append(offline, client.DeviceID)
		}
	}

	return offline
}

func (h *Hub) SendToDevice(
	deviceID string,
	payload any,
) error {

	client, ok := h.Get(deviceID)

	if !ok {
		return fmt.Errorf(
			"device not found",
		)
	}

	return client.Send(payload)
}

func (h *Hub) AddPending(
	cmd *models.PendingCommand,
) {

	h.mu.Lock()
	defer h.mu.Unlock()

	h.pending[cmd.CommandID] = cmd
}

func (h *Hub) RemovePending(
	commandID string,
) {

	h.mu.Lock()
	defer h.mu.Unlock()

	delete(
		h.pending,
		commandID,
	)
}

func (h *Hub) GetPending(
	commandID string,
) (*models.PendingCommand, bool) {

	h.mu.RLock()
	defer h.mu.RUnlock()

	cmd, ok := h.pending[commandID]

	return cmd, ok
}

func (h *Hub) ExpiredCommands(
	timeout time.Duration,
) []*models.PendingCommand {

	h.mu.RLock()
	defer h.mu.RUnlock()

	var expired []*models.PendingCommand

	for _, cmd := range h.pending {

		if time.Since(cmd.SentAt) > timeout {
			expired = append(
				expired,
				cmd,
			)
		}
	}

	return expired
}
