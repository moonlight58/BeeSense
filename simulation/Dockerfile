# Python image
FROM python:3.14.10-alpine
WORKDIR /usr/src/app

# Copy the dependencies list first
COPY requirements.txt ./
RUN pip install --no-cache-dir -r requirements.txt

COPY . .

# Never run as root inside the container
CMD ["python", "virtual_hive.py"]