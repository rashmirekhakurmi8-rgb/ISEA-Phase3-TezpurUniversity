set terminal png size 800,600
set output 'graphs/message_type_distribution.png'
set title 'Broadcast vs Private Messages'
set style data histograms
set style fill solid
set xlabel 'Clients'
set ylabel 'Count'
plot 'performance_results.csv' using 2:xtic(1) title 'Broadcast', '' using 3 title 'Private'
