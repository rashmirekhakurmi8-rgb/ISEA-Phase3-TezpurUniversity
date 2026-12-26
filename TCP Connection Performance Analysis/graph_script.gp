set terminal png size 900,600
set datafile separator ','
set grid
set key outside

set output 'graphs/mode_vs_response_time.png'
set title 'Mode vs Average Response Time'
set xlabel 'Message Size (Bytes)'
set ylabel 'Average Response Time (Seconds)'
plot 'result_table.csv' using 6:8 every ::1::3 with linespoints lw 2 title 'Persistent',\
'result_table.csv' using 6:8 every ::4::6 with linespoints lw 2 title 'New Connection'

set output 'graphs/message_size_vs_throughput.png'
set title 'Message Size vs Throughput'
set xlabel 'Message Size (Bytes)'
set ylabel 'Throughput (Bytes/sec)'
plot 'result_table.csv' using 6:9 every ::1::3 with linespoints lw 2 title 'Persistent',\
'result_table.csv' using 6:9 every ::4::6 with linespoints lw 2 title 'New Connection'

set output 'graphs/message_response_time.png'
set title 'Response Time for Every Message'
set xlabel 'Message Number'
set ylabel 'Response Time (Seconds)'
plot 'message_response_log.csv' using 5:6 every ::1::30 with linespoints lw 2 title 'Persistent',\
'message_response_log.csv' using 5:6 every ::31::60 with linespoints lw 2 title 'New Connection'
