# Exercise the installed command line, including its exit status and streams.
string(RANDOM LENGTH 12 token)
set(work "${CMAKE_CURRENT_BINARY_DIR}/batch-${token}")
file(MAKE_DIRECTORY "${work}")
function(check_batch code pattern)
    execute_process(COMMAND "${program}" --batch ${ARGN}
        WORKING_DIRECTORY "${work}" TIMEOUT 20
        RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT "${result}" STREQUAL "${code}" OR
       (code EQUAL 0 AND NOT out MATCHES "${pattern}") OR
       (NOT code EQUAL 0 AND NOT err MATCHES "${pattern}"))
        message(FATAL_ERROR "${ARGN} returned ${result}, expected ${code} and ${pattern}\n${out}\n${err}")
    endif()
endfunction()

# In a batch the explicit equation wins over the example's stored one.
check_batch(0 "requested=1 fitted=1 written=1" --model k --example kcat --fit --report override.txt)
file(READ "${work}/override.txt" override)
if(NOT override MATCHES "Slope" OR override MATCHES "Vmax")
    message(FATAL_ERROR "Expected a straight-line fit with the batch model override")
endif()

set(hill --model b --import "${examples}/substrate/hill_runs.csv" --analyse-all)
check_batch(0 "requested=4 fitted=4 written=4" ${hill} --report hill.txt)
file(READ "${work}/hill.txt" report)
string(REGEX MATCHALL "RESULTS of" fits "${report}")
list(LENGTH fits count)
if(NOT count EQUAL 4)
    message(FATAL_ERROR "Expected four Hill reports, got ${count} in ${report}")
endif()

check_batch(1 "requested=4 fitted=4 written=0" ${hill} --report missing/results.txt)
check_batch(2 "--weights" ${hill} --weights invalid --report rejected.txt)
check_batch(2 "--model" --example kcat --fit --model nonsense)
check_batch(2 "--enzyme" ${hill} --enzyme 1,year)
check_batch(2 "--unknown" ${hill} --unknown)
check_batch(2 "Duplicate" ${hill} --model b)
check_batch(2 "--import" ${hill} --example michaelis-menten)

check_batch(2 "--report" ${hill} --report)
check_batch(2 "--fit" ${hill} --fit)
check_batch(2 "--open" --open --fit)
check_batch(1 "missing.csv" --import missing.csv --fit)
check_batch(0 "requested=1 fitted=1 written=0" --example michaelis-menten --fit)
check_batch(0 "requested=1 fitted=1 written=1" --example kcat --fit --report single.txt)
file(READ "${work}/single.txt" single)
string(REGEX MATCHALL "RESULTS of" single_fits "${single}")
list(LENGTH single_fits single_count)
if(NOT single_count EQUAL 1)
    message(FATAL_ERROR "A single fit wrote ${single_count} reports")
endif()
check_batch(0 "requested=4 fitted=4 written=1" --example competitive --fit --report joint.txt)
file(WRITE "${work}/levels.csv" "S,WT,Mutant\n1,2,3\n2,4,5\n3,5,6\n4,6,7\n")
check_batch(2 "--report" --import levels.csv --fit --report levels.csv)
check_batch(1 "needs its" --model m --import levels.csv --analyse-all --report rejected.txt)
file(WRITE "${work}/partial.csv" "X,First,Second\n1,3,7\n2,5,\n3,7,\n4,9,\n")
check_batch(1 "requested=2 fitted=1 written=0" --model k --import partial.csv --analyse-all --report rejected.txt)
file(WRITE "${work}/fixed.kinetics" [=[Kinetics analysis
format = 2
equation = a
parameter = Km; fixed = 1; value = 0
parameter = Vmax; fixed = 1; value = 10
run = enzyme
fitted = 0
0,0
1,3
2,5
4,7
8,8
]=])
check_batch(1 "requested=1 fitted=0 written=0" --open fixed.kinetics --fit --report rejected.txt)
if(EXISTS "${work}/rejected.txt")
    message(FATAL_ERROR "An unsuccessful batch produced a report")
endif()
file(REMOVE_RECURSE "${work}")
