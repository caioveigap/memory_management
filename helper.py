# Bin size list

size = 16
bin_sizes = []

bin_index = 1

for i in range(0, 31):
    size += 16
    bin_s = (f"Bin {bin_index}", size)
    bin_sizes.append(bin_s)
    bin_index += 1


for i in range(0, 8):
    size *= 2
    bin_s = (f"Bin {bin_index}", size)
    bin_sizes.append(bin_s)
    bin_index += 1



for b in bin_sizes:
    print(f"{b[0]}: {b[1]}")
    if b[1] == 512:
        print("----------------------")