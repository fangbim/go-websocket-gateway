package main

import (
	"fmt"
	"log"
)

func main() {

	cfg := LoadConfig()

	log.Printf(
		"starting %d devices\n",
		cfg.Devices,
	)

	for i := 1; i <= cfg.Devices; i++ {

		deviceID := fmt.Sprintf(
			"KWH%03d",
			i,
		)

		device, err := NewDevice(
			deviceID,
		)

		if err != nil {

			log.Printf(
				"failed %s: %v",
				deviceID,
				err,
			)

			continue
		}

		device.Start()
	}

	select {}
}
