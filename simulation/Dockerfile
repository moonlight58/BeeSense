# Python image, available for x86-64 (your laptop) and arm64 (Raspberry Pi 4/5)
FROM python:3.14.10-alpine
WORKDIR /simulation
# Copy the dependencies list first
COPY requirements.txt ./
RUN pip install --no-cache-dir -r requirements.txt

# Never run as root inside the container
CMD ["python3", "virtual_hive.py"]
