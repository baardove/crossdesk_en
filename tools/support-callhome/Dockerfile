FROM python:3.12-slim

WORKDIR /app
COPY server.py /app/server.py

ENV SUPPORT_HOST=0.0.0.0 \
    SUPPORT_PORT=9100 \
    SUPPORT_TTL_SECONDS=35

EXPOSE 9100

CMD ["python3", "/app/server.py"]
