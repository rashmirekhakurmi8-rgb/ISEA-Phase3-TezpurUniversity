import matplotlib.pyplot as plt
import pandas as pd

df = pd.read_csv("performance_results.csv")

plt.figure()
plt.plot(df["clients"], df["avg_delivery_time_ms"], marker='o')
plt.title("Clients vs Average Delivery Time")
plt.xlabel("Number of Clients")
plt.ylabel("Avg Delivery Time (ms)")
plt.savefig("graphs/clients_vs_delay.png")

plt.figure()
plt.plot(df["clients"], df["throughput_msgs_per_sec"], marker='o')
plt.title("Clients vs Throughput")
plt.xlabel("Number of Clients")
plt.ylabel("Throughput (msgs/sec)")
plt.savefig("graphs/clients_vs_throughput.png")