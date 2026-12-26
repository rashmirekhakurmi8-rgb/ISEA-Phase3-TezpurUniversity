set terminal png size 800,600
set output 'graphs/clients_vs_delay.png'
set title 'Number of Clients vs Average Delivery Time'
set xlabel 'Number of Clients'
set ylabel 'Avg Delay (ms)'
set grid
plot 'performance_results.csv' using 1:4 with linespoints title 'Avg Delay'
