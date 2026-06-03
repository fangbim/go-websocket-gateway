package models

type Ack struct {
	CommandID string `json:"command_id"`
	Status    string `json:"status"`
}
