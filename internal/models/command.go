package models

type Command struct {
	CommandID string `json:"command_id"`
	Action    string `json:"action"`
}
