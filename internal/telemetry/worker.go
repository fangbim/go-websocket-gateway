package telemetry

import "log"

func StartWorker(
	id int,
) {

	go func() {

		for msg := range Queue {

			log.Printf(
				"[WORKER-%d] processing %s",
				id,
				msg.DeviceID,
			)

			Process(msg)
		}
	}()
}
