# Hospital Patient Triage & Bed Allocator — Project Blog



## Introduction

Hospital Patient Triage & Bed Allocator is an Operating Systems Lab project developed in C. The project simulates a hospital emergency-room system where patients arrive with different severity levels, are assigned priorities, allocated beds, treated as separate processes, and discharged after treatment.

This project combines multiple Operating Systems concepts in one practical system, including process management, inter-process communication, POSIX threads, synchronization, semaphores, CPU scheduling, shared memory, memory allocation, paging, and fragmentation handling.

---

## Problem Statement

In a hospital emergency room, multiple patients can arrive at the same time. Some patients are critical and need urgent care, while others can wait. Hospital beds are limited, so the system must decide which patient should be admitted first and which bed should be assigned.

This project solves this problem by using a triage-based priority system, synchronized bed allocation, and process-based patient treatment simulation.

---

## Project Objective

The main objective of this project is to practically demonstrate important Operating Systems concepts in a real-world inspired hospital scenario.

The project demonstrates:

- Process creation using `fork()`
- Program replacement using `execv()`
- Zombie process prevention using `SIGCHLD`
- Inter-process communication using anonymous pipes and named FIFOs
- Shared memory for bed tracking
- POSIX threads for concurrent hospital operations
- Mutexes and condition variables for synchronization
- Semaphores for limited resources
- Priority-based patient scheduling
- FCFS and SJF scheduling simulation
- Best-Fit, First-Fit, and Worst-Fit memory allocation
- Coalescing, external fragmentation, and paging simulation

---

## How the System Works

The system starts with the hospital admission manager. Patients are entered using the `triage.sh` script. The script takes patient name, age, and severity as input.

Example:

```bash
./scripts/triage.sh Ahmed 30 9
