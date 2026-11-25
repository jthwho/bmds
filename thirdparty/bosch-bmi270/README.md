# Bosch BMI270 configuration file

The BMI270 runs its features (any-motion among them) from a configuration file loaded into it at
power-up. `bmi270_config.c` is that array, copied unchanged from Bosch Sensortec's
`bmi270.c` (BMI270_SensorAPI v2.86.1, commit 41129fcfe39c583ee5462d79195741945d51c1fe,
https://github.com/boschsensortec/BMI270_SensorAPI; that file's sha256 starts f6446867378bbcc9), with its
copyright notice. BSD-3-Clause (`LICENSE`). Nothing else of the API is used: BMDS's driver is its
own (`components/bmds_drivers/src/bmi270.cpp`, devplan/imu.md).
