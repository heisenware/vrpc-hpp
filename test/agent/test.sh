#!/bin/bash

# Make sure the script runs in the directory in which it is placed
DIR=$(dirname `[[ $0 = /* ]] && echo "$0" || echo "$PWD/${0#./}"`)
cd $DIR

# Create project name
PROJECT=agent

# Name of the container running the test
export TEST_CONT=${PROJECT}_testrunner

# define some colors to use for output
RED='\033[0;31m'
GREEN='\033[0;32m'
NC='\033[0m'

# kill and remove any running containers
cleanup () {
  docker compose -p ${PROJECT} kill; docker compose -p ${PROJECT} rm -fv
}
# catch unexpected failures, do cleanup and output an error message
trap 'cleanup ; printf "${RED}Tests Failed For Unexpected Reasons${NC}\n"'\
  HUP INT QUIT PIPE TERM

# copy the current vrpc headers into the fixtures
cp -rf ../../include/vrpc fixtures/agent1/
cp -rf ../../include/vrpc fixtures/agent2/
cp -rf ../../include/vrpc fixtures/agent3/

# run the composed services
docker compose build && docker compose -p ${PROJECT} up -d

if [ $? -ne 0 ]; then
  printf "${RED}Docker Compose Failed (${TEST_CONT})${NC}\n"
  cleanup
  exit -1
fi

docker logs -f ${TEST_CONT}

EXIT_CODE=`docker inspect ${TEST_CONT} --format='{{.State.ExitCode}}'`

# an agent with a stuck call ends with a code of its own
STUCK_CODE=`docker inspect ${PROJECT}-strict-1 --format='{{.State.ExitCode}}'`
if [ "$EXIT_CODE" == "0" ] && [ "$STUCK_CODE" != "70" ]; then
  printf "${RED}The stuck agent ended with code ${STUCK_CODE}, not 70${NC}\n"
  EXIT_CODE=1
fi

# instances are to survive a restart of the broker
if [ "$EXIT_CODE" == "0" ]; then
  docker compose -p ${PROJECT} restart broker
  docker compose -p ${PROJECT} run --rm client /app/wait-for.sh broker:1883 -- \
    node_modules/.bin/mocha test-after-restart.js --colors --exit
  EXIT_CODE=$?
fi

if [ -z ${EXIT_CODE+x} ] || [ "$EXIT_CODE" != "0" ]; then
  printf "${RED}Tests Failed (${TEST_CONT})${NC} - Exit Code: $EXIT_CODE\n"
else
  printf "${GREEN}Tests Passed (${TEST_CONT})${NC}\n"
fi

# call the cleanup fuction
cleanup

# exit the script with the same code as the test service code
exit $EXIT_CODE
