set terminal png size 800,600
set output 'graphs/clients_vs_throughput.png'
set title 'Number of Clients vs Throughput'
set xlabel 'Number of Clients'
set ylabel 'Throughput (msgs/sec)'
set grid
plot 'performance_results.csv' using 1:5 with linespoints title 'Throughput'
