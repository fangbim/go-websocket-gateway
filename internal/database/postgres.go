package database

import (
	"context"

	"github.com/jackc/pgx/v5/pgxpool"
)

var DB *pgxpool.Pool

func Connect() error {

	pool, err := pgxpool.New(
		context.Background(),
		"postgres://kwhuser:password123@localhost:5432/kwh_gateway",
	)

	if err != nil {
		return err
	}

	DB = pool

	return nil
}
