package models

import "time"

type PendingCommand struct {
	CommandID string
	DeviceID  string
	Action    string
	SentAt    time.Time

	RetryCount int
}
