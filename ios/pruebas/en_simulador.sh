#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-only
# Un programa de pruebas, dentro del simulador KV_SIMULADOR (su UDID). ctest lo pone delante de cada prueba.
exec xcrun simctl spawn "${KV_SIMULADOR:-booted}" "$@"
