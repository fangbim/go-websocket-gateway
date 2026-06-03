package main

import "flag"

type Config struct {
	Devices int
}

func LoadConfig() Config {
	var cfg Config

	flag.IntVar(
		&cfg.Devices,
		"device",
		1,
		"number of devices to simulate",
	)

	flag.Parse()

	return cfg
}
