package websocket

import (
	"sync"
	"time"

	"github.com/gorilla/websocket"
)

type Client struct {
	DeviceID string
	Conn     *websocket.Conn
	LastSeen time.Time
	Online   bool

	WriteMu sync.Mutex
}

func (c *Client) Send(v any) error {
	c.WriteMu.Lock()
	defer c.WriteMu.Unlock()

	return c.Conn.WriteJSON(v)
}
